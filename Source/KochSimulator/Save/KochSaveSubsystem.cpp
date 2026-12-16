// See KochSaveSubsystem.h.

#include "Save/KochSaveSubsystem.h"
#include "AI/KochDifficultySubsystem.h"
#include "AI/KochGateEncounter.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Narrative/KochStoryFlowSubsystem.h"
#include "UI/KochUISettings.h"
#include "Variant_Shooter/ShooterCharacter.h"
#include "Variant_Shooter/Weapons/ShooterWeapon.h"
#include "Weapons/KochInventoryComponent.h"
#include "World/KochCheckpoint.h"
#include "World/KochCheckpointSubsystem.h"
#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "WorldPartition/WorldPartitionSubsystem.h"
#include "KochSimulator.h"

namespace
{
	const TCHAR* const KochSaveSlot = TEXT("KochSave");
	constexpr int32 KochSaveUser = 0;              // PC: always 0
	constexpr int32 KochThumbWidth = 480;          // px; height keeps the viewport's aspect
	constexpr int32 KochThumbQuality = 85;         // JPEG
	// Metal hands the back buffer to the display before a no-UI screenshot reads it: the pixels are garbage on Mac.
	// Chapters use the location stills there instead (this also hides bad thumbnails in existing saves).
	constexpr bool bKochThumbnails = !PLATFORM_MAC;

	/** Location still of a checkpoint (Scripts/Unreal/story/import_loading_images.py: gate, yard, garden). */
	UTexture2D* LoadCheckpointStill(FName CheckpointId)
	{
		const FString Id = CheckpointId.ToString();
		const TCHAR* Path = TEXT("/Game/KochSimulator/UI/Loading/T_Loading_KeyArt.T_Loading_KeyArt");
		if (Id.Contains(TEXT("Garden")) || Id.Contains(TEXT("Gazebo")) || Id.Contains(TEXT("Finale")))
		{
			Path = TEXT("/Game/KochSimulator/UI/Loading/T_Loading_BlockCHall.T_Loading_BlockCHall"); // the garden shot
		}
		else if (Id.Contains(TEXT("Yard")) || Id.Contains(TEXT("Alley")) || Id.Contains(TEXT("Hall")))
		{
			Path = TEXT("/Game/KochSimulator/UI/Loading/T_Loading_Yard.T_Loading_Yard");
		}
		return TSoftObjectPtr<UTexture2D>(FSoftObjectPath(Path)).LoadSynchronous();
	}
	constexpr float KochThumbTimeout = 1.0f;       // s to wait for the viewport capture before saving without it
	constexpr float KochStreamingPoll = 0.1f;      // s
	constexpr double KochStreamingTimeout = 20.0;  // s; restore anyway after this (slow disk)
	constexpr double KochGroundTraceUp = 300.0;    // cm above the spawn to start the ground trace
	constexpr double KochGroundTraceDown = 3000.0; // cm below
	constexpr float KochRestoreFadeIn = 1.0f;      // s
	const FName KochSavePlayerDied(TEXT("Player.Died"));
	const FName KochSaveGateWon(TEXT("Gate.Won"));

	TAutoConsoleVariable<int32> CVarKochSaveDisabled(
		TEXT("koch.SaveDisabled"), 0,
		TEXT("1 = reaching a checkpoint does not autosave (Continue and Chapters keep the old file)."),
		ECVF_Default);

	FAutoConsoleCommandWithWorld KochSaveClearCommand(
		TEXT("koch.SaveClear"),
		TEXT("Deletes the save file (Continue and Chapters disappear)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UKochSaveSubsystem* Saves = UKochSaveSubsystem::Get(World))
			{
				Saves->ClearSave();
			}
		}));
}

UKochSaveSubsystem* UKochSaveSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : Cast<UGameInstance>(WorldContextObject);
	return GameInstance ? GameInstance->GetSubsystem<UKochSaveSubsystem>() : nullptr;
}

void UKochSaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// small file (a few thumbnails): a blocking read at startup is cheaper than racing the menu
	if (UGameplayStatics::DoesSaveGameExist(KochSaveSlot, KochSaveUser))
	{
		UKochSaveGame* Loaded = Cast<UKochSaveGame>(UGameplayStatics::LoadGameFromSlot(KochSaveSlot, KochSaveUser));
		if (Loaded && Loaded->Version == UKochSaveGame::LatestVersion)
		{
			Save = Loaded;
		}
		else
		{
			UE_LOG(LogKochSimulator, Warning, TEXT("Save: %s is unreadable or an old version; starting a new one."), KochSaveSlot);
		}
	}
	if (!Save)
	{
		Save = Cast<UKochSaveGame>(UGameplayStatics::CreateSaveGameObject(UKochSaveGame::StaticClass()));
	}

	InitActorsHandle = FWorldDelegates::OnWorldInitializedActors.AddUObject(this, &UKochSaveSubsystem::HandleWorldInitializedActors);
	TearDownHandle = FWorldDelegates::OnWorldBeginTearDown.AddUObject(this, &UKochSaveSubsystem::HandleWorldBeginTearDown);
}

void UKochSaveSubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldInitializedActors.Remove(InitActorsHandle);
	FWorldDelegates::OnWorldBeginTearDown.Remove(TearDownHandle);
	if (bScreenshotBound)
	{
		UGameViewportClient::OnScreenshotCaptured().Remove(ScreenshotHandle);
		bScreenshotBound = false;
	}
	Super::Deinitialize();
}

////////////////////////////////////////////////////////////////////
// Menu API

bool UKochSaveSubsystem::HasSave() const
{
	return GetLastChapter() != nullptr;
}

const TArray<FKochSavedChapter>& UKochSaveSubsystem::GetChapters() const
{
	return Save->Chapters;
}

const FKochSavedChapter* UKochSaveSubsystem::GetLastChapter() const
{
	return Save && !Save->LastChapterId.IsNone() ? Save->FindChapter(Save->LastChapterId) : nullptr;
}

UTexture2D* UKochSaveSubsystem::GetChapterImage(FName CheckpointId)
{
	if (const TObjectPtr<UTexture2D>* Cached = ImageCache.Find(CheckpointId))
	{
		return *Cached;
	}
	const FKochSavedChapter* Chapter = Save ? Save->FindChapter(CheckpointId) : nullptr;
	if (!Chapter)
	{
		return nullptr;
	}
	if (!bKochThumbnails || Chapter->Thumbnail.IsEmpty())
	{
		UTexture2D* Still = LoadCheckpointStill(CheckpointId);
		if (Still)
		{
			ImageCache.Add(CheckpointId, Still);
		}
		return Still;
	}
	UTexture2D* Texture = FImageUtils::ImportBufferAsTexture2D(Chapter->Thumbnail);
	if (Texture)
	{
		ImageCache.Add(CheckpointId, Texture);
	}
	return Texture;
}

void UKochSaveSubsystem::ContinueGame()
{
	if (const FKochSavedChapter* Chapter = GetLastChapter())
	{
		OpenRun(*Chapter);
	}
}

void UKochSaveSubsystem::StartChapter(FName CheckpointId)
{
	if (const FKochSavedChapter* Chapter = Save ? Save->FindChapter(CheckpointId) : nullptr)
	{
		OpenRun(*Chapter);
	}
}

void UKochSaveSubsystem::NewGame()
{
	Pending.Reset();
	FiredEvents.Reset();
	BankedPlaytime = 0.0f;
	PendingLoadImage = nullptr;
	PendingLoadCaption = FText::GetEmpty();
	UGameplayStatics::OpenLevelBySoftObjectPtr(GetGameInstance()->GetWorld(), GetDefault<UKochUISettings>()->PrologueMap);
}

void UKochSaveSubsystem::OpenRun(const FKochSavedChapter& Chapter)
{
	// copy first: Chapter lives in the save's array
	FPendingRestore Restore;
	Restore.Run = Chapter.Run;
	PendingLoadImage = GetChapterImage(Chapter.Run.CheckpointId);
	PendingLoadCaption = Chapter.Caption;
	FiredEvents = TSet<FName>(Restore.Run.FiredEvents);
	BankedPlaytime = Restore.Run.PlaytimeSeconds;
	if (UKochDifficultySubsystem* Difficulty = GetGameInstance()->GetSubsystem<UKochDifficultySubsystem>())
	{
		Difficulty->SetDifficulty(static_cast<EKochDifficulty>(FMath::Min<uint8>(Restore.Run.Difficulty, static_cast<uint8>(EKochDifficulty::Hard))));
	}
	Pending = MoveTemp(Restore);
	UE_LOG(LogKochSimulator, Log, TEXT("Save: loading chapter %s (order %d)"), *Pending->Run.CheckpointId.ToString(), Pending->Run.CheckpointOrder);
	UGameplayStatics::OpenLevelBySoftObjectPtr(GetGameInstance()->GetWorld(), GetDefault<UKochUISettings>()->PrologueMap);
}

void UKochSaveSubsystem::ClearSave()
{
	UGameplayStatics::DeleteGameInSlot(KochSaveSlot, KochSaveUser);
	Save = Cast<UKochSaveGame>(UGameplayStatics::CreateSaveGameObject(UKochSaveGame::StaticClass()));
	ImageCache.Reset();
	UE_LOG(LogKochSimulator, Display, TEXT("Save: deleted."));
}

////////////////////////////////////////////////////////////////////
// Recording

void UKochSaveSubsystem::HandleWorldInitializedActors(const FActorsInitializedParams& Params)
{
	UWorld* World = Params.World;
	if (!World || !World->IsGameWorld() || World->GetGameInstance() != GetGameInstance()
		|| !UKochStoryFlowSubsystem::IsPrologueWorld(*World))
	{
		return;
	}
	BindWorld(*World);
	if (Pending.IsSet())
	{
		// before the players spawn: the game mode then starts the pawn at the restored checkpoint
		ApplyCheckpoints(*World);
		WorldBeginPlayHandle = World->OnWorldBeginPlay.AddUObject(this, &UKochSaveSubsystem::HandleRestoredWorldBeginPlay);
	}
}

void UKochSaveSubsystem::BindWorld(UWorld& World)
{
	GameWorld = &World;
	WorldStartTime = World.GetUnpausedTimeSeconds();
	if (UKochNarrativeSubsystem* Narrative = World.GetSubsystem<UKochNarrativeSubsystem>())
	{
		Narrative->OnStoryEvent.AddUniqueDynamic(this, &UKochSaveSubsystem::HandleStoryEvent);
	}
	if (UKochCheckpointSubsystem* Checkpoints = World.GetSubsystem<UKochCheckpointSubsystem>())
	{
		CheckpointHandle = Checkpoints->OnCheckpointReached.AddUObject(this, &UKochSaveSubsystem::HandleCheckpointReached);
	}
}

void UKochSaveSubsystem::HandleWorldBeginTearDown(UWorld* World)
{
	if (!World || World != GameWorld.Get())
	{
		return;
	}
	if (PendingSave.IsSet())
	{
		FinishPendingSave(); // leaving right after a checkpoint: keep it, without the thumbnail
	}
	BankedPlaytime += static_cast<float>(World->GetUnpausedTimeSeconds() - WorldStartTime);
	World->GetTimerManager().ClearTimer(StreamingTimer);
	World->GetTimerManager().ClearTimer(ThumbnailTimeout);
	World->OnWorldBeginPlay.Remove(WorldBeginPlayHandle);
	if (UKochNarrativeSubsystem* Narrative = World->GetSubsystem<UKochNarrativeSubsystem>())
	{
		Narrative->OnStoryEvent.RemoveDynamic(this, &UKochSaveSubsystem::HandleStoryEvent);
	}
	if (UKochCheckpointSubsystem* Checkpoints = World->GetSubsystem<UKochCheckpointSubsystem>())
	{
		Checkpoints->OnCheckpointReached.Remove(CheckpointHandle);
	}
	if (Pending.IsSet() && Pending->bAppliedCheckpoints)
	{
		Pending.Reset(); // quit during the restore
	}
	GameWorld.Reset();
}

void UKochSaveSubsystem::HandleStoryEvent(FName EventName)
{
	if (EventName != KochSavePlayerDied)
	{
		FiredEvents.Add(EventName);
	}
}

void UKochSaveSubsystem::HandleCheckpointReached(AKochCheckpoint* Checkpoint)
{
	if (!Checkpoint || !Checkpoint->ShouldSave() || IsRestoring() || CVarKochSaveDisabled.GetValueOnGameThread() != 0)
	{
		return;
	}
	if (PendingSave.IsSet())
	{
		FinishPendingSave(); // two checkpoints in a row: the first one goes without its picture
	}
	FKochSavedChapter& Chapter = PendingSave.Emplace();
	Chapter.Caption = Checkpoint->GetCaption();
	Chapter.Run.CheckpointId = Checkpoint->GetSaveId();
	Chapter.Run.CheckpointOrder = Checkpoint->GetOrder();
	// the rest of the run state is read when the file is written (next frame): the checkpoint sets its objective after this
	RequestThumbnail();
	if (UWorld* World = GameWorld.Get())
	{
		World->GetTimerManager().SetTimer(ThumbnailTimeout, this, &UKochSaveSubsystem::FinishPendingSave, KochThumbTimeout, false);
	}
}

void UKochSaveSubsystem::RequestThumbnail()
{
	if (!bKochThumbnails)
	{
		return; // the timeout saves without a picture
	}
	// another capture (the kill test's file screenshots) is pending: skip, the timeout saves without a picture
	if (FScreenshotRequest::IsScreenshotRequested() || bScreenshotBound)
	{
		return;
	}
	// bound only while ours is pending: with a listener the viewport hands the pixels over instead of writing a file
	ScreenshotHandle = UGameViewportClient::OnScreenshotCaptured().AddUObject(this, &UKochSaveSubsystem::HandleScreenshot);
	bScreenshotBound = true;
	FScreenshotRequest::RequestScreenshot(/*bInShowUI*/ false, /*bInRestrictToGameViewport*/ true);
}

void UKochSaveSubsystem::HandleScreenshot(int32 Width, int32 Height, const TArray<FColor>& Colors)
{
	UGameViewportClient::OnScreenshotCaptured().Remove(ScreenshotHandle);
	bScreenshotBound = false;
	if (!PendingSave.IsSet() || Width <= 0 || Height <= 0 || Colors.Num() != Width * Height)
	{
		return;
	}
	const int32 ThumbHeight = FMath::Max(1, FMath::RoundToInt(static_cast<float>(KochThumbWidth) * Height / Width));
	TArray<FColor> Small;
	Small.SetNumUninitialized(KochThumbWidth * ThumbHeight);
	FImageUtils::ImageResize(Width, Height, Colors, KochThumbWidth, ThumbHeight, Small, /*bResizeSRGBinLinearSpace*/ false);
	TArray64<uint8> Jpeg;
	if (FImageUtils::CompressImage(Jpeg, TEXT("jpg"), FImageView(Small.GetData(), KochThumbWidth, ThumbHeight), KochThumbQuality))
	{
		PendingSave->Thumbnail = TArray<uint8>(Jpeg.GetData(), static_cast<int32>(Jpeg.Num()));
		ImageCache.Remove(PendingSave->Run.CheckpointId);
	}
	FinishPendingSave();
}

void UKochSaveSubsystem::FinishPendingSave()
{
	if (UWorld* World = GameWorld.Get())
	{
		World->GetTimerManager().ClearTimer(ThumbnailTimeout);
	}
	if (!PendingSave.IsSet())
	{
		return;
	}
	FKochSavedChapter Chapter = MoveTemp(PendingSave.GetValue());
	PendingSave.Reset();

	UWorld* World = GameWorld.Get();
	const UKochCheckpointSubsystem* Checkpoints = World ? World->GetSubsystem<UKochCheckpointSubsystem>() : nullptr;
	if (const AKochCheckpoint* Checkpoint = Checkpoints ? Checkpoints->FindCheckpointById(Chapter.Run.CheckpointId) : nullptr)
	{
		CaptureRunState(*Checkpoint, Chapter.Run);
	}
	Chapter.SavedAt = FDateTime::Now();
	const FName Id = Chapter.Run.CheckpointId;
	Save->FindOrAddChapter(Id, Chapter.Run.CheckpointOrder) = MoveTemp(Chapter);
	Save->LastChapterId = Id;
	WriteSave();
}

void UKochSaveSubsystem::CaptureRunState(const AKochCheckpoint& Checkpoint, FKochSavedRun& OutRun) const
{
	UWorld* World = Checkpoint.GetWorld();
	OutRun.CheckpointId = Checkpoint.GetSaveId();
	OutRun.CheckpointOrder = Checkpoint.GetOrder();
	OutRun.Map = GetDefault<UKochUISettings>()->PrologueMap.ToSoftObjectPath();
	if (const UKochNarrativeSubsystem* Narrative = World->GetSubsystem<UKochNarrativeSubsystem>())
	{
		OutRun.Objective = Narrative->GetObjective();
	}
	OutRun.Difficulty = static_cast<uint8>(UKochDifficultySubsystem::GetCurrent(World));
	OutRun.FiredEvents = FiredEvents.Array();
	OutRun.PlaytimeSeconds = BankedPlaytime + static_cast<float>(World->GetUnpausedTimeSeconds() - WorldStartTime);
	OutRun.HealthFraction = 1.0f;
	OutRun.Weapons.Reset();
	const AShooterCharacter* Hero = Cast<AShooterCharacter>(UGameplayStatics::GetPlayerPawn(World, 0));
	const UKochInventoryComponent* Inventory = Hero ? Hero->GetInventory() : nullptr;
	if (!Inventory)
	{
		return;
	}
	for (uint8 Slot = static_cast<uint8>(EKochItemSlot::Primary); Slot <= static_cast<uint8>(EKochItemSlot::Heavy); ++Slot)
	{
		if (const AShooterWeapon* Weapon = Inventory->GetWeaponInSlot(static_cast<EKochItemSlot>(Slot)))
		{
			FKochSavedWeapon& Saved = OutRun.Weapons.AddDefaulted_GetRef();
			Saved.Slot = Slot;
			Saved.WeaponClass = FSoftClassPath(Weapon->GetClass());
			Saved.Magazine = Weapon->GetBulletCount();
			Saved.Reserve = Weapon->GetReserveAmmo();
		}
	}
}

void UKochSaveSubsystem::WriteSave()
{
	Save->Version = UKochSaveGame::LatestVersion;
	// serialises on the game thread now; only the disk write runs in the background, so Save may change afterwards
	UGameplayStatics::AsyncSaveGameToSlot(Save, KochSaveSlot, KochSaveUser,
		FAsyncSaveGameToSlotDelegate::CreateLambda([](const FString& Slot, const int32, bool bSuccess)
		{
			UE_LOG(LogKochSimulator, Log, TEXT("Save: %s %s"), *Slot, bSuccess ? TEXT("written") : TEXT("FAILED"));
		}));
}

////////////////////////////////////////////////////////////////////
// Restoring

void UKochSaveSubsystem::ApplyCheckpoints(UWorld& World)
{
	UKochCheckpointSubsystem* Checkpoints = World.GetSubsystem<UKochCheckpointSubsystem>();
	if (!Checkpoints)
	{
		return;
	}
	const int32 Order = Pending->Run.CheckpointOrder;
	for (TActorIterator<AKochCheckpoint> It(&World); It; ++It)
	{
		if (It->GetOrder() <= Order)
		{
			Checkpoints->RestoreCheckpoint(*It);
		}
	}
	if (!Checkpoints->FindCheckpointById(Pending->Run.CheckpointId))
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Save: checkpoint %s is not in the map; the run restarts at the nearest earlier one."),
			*Pending->Run.CheckpointId.ToString());
	}
	Pending->bAppliedCheckpoints = true;
}

void UKochSaveSubsystem::HandleRestoredWorldBeginPlay()
{
	UWorld* World = GameWorld.Get();
	if (!World || !Pending.IsSet())
	{
		return;
	}
	World->OnWorldBeginPlay.Remove(WorldBeginPlayHandle);
	const FKochSavedRun& Run = Pending->Run;

	if (UKochNarrativeSubsystem* Narrative = World->GetSubsystem<UKochNarrativeSubsystem>(); Narrative && !Run.Objective.IsEmpty())
	{
		Narrative->SetObjective(Run.Objective);
	}
	if (FiredEvents.Contains(KochSaveGateWon))
	{
		for (TActorIterator<AKochGateEncounter> It(World); It; ++It)
		{
			It->RestoreWon();
		}
	}

	// hold the hero still in the dark until the cells under him are in, or he falls through the unloaded ground
	APlayerController* Controller = World->GetFirstPlayerController();
	if (ACharacter* Hero = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr)
	{
		Hero->GetCharacterMovement()->DisableMovement();
	}
	if (Controller && Controller->PlayerCameraManager)
	{
		Controller->PlayerCameraManager->SetManualCameraFade(1.0f, FLinearColor::Black, false);
	}
	RestoreStartTime = World->GetRealTimeSeconds();
	World->GetTimerManager().SetTimer(StreamingTimer, this, &UKochSaveSubsystem::PollStreaming, KochStreamingPoll, true);
}

void UKochSaveSubsystem::PollStreaming()
{
	UWorld* World = GameWorld.Get();
	if (!World)
	{
		return;
	}
	// streaming can read "complete" before the first update has asked for the cells around the new pawn: also wait for
	// solid ground under him
	const UWorldPartitionSubsystem* Partition = World->GetSubsystem<UWorldPartitionSubsystem>();
	bool bStreamed = !Partition || Partition->IsStreamingCompleted();
	const APawn* Hero = UGameplayStatics::GetPlayerPawn(World, 0);
	if (bStreamed && Hero)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(KochSaveGroundWait), false, Hero);
		const FVector From = Hero->GetActorLocation();
		bStreamed = World->LineTraceTestByChannel(From + FVector(0.0, 0.0, KochGroundTraceUp), From - FVector(0.0, 0.0, KochGroundTraceDown), ECC_Visibility, Params);
	}
	if (bStreamed || World->GetRealTimeSeconds() - RestoreStartTime > KochStreamingTimeout)
	{
		if (!bStreamed)
		{
			UE_LOG(LogKochSimulator, Warning, TEXT("Save: streaming not complete after %.0f s; restoring anyway."), KochStreamingTimeout);
		}
		FinishRestore();
	}
}

void UKochSaveSubsystem::FinishRestore()
{
	UWorld* World = GameWorld.Get();
	if (!World || !Pending.IsSet())
	{
		return;
	}
	World->GetTimerManager().ClearTimer(StreamingTimer);
	const FKochSavedRun Run = Pending->Run;

	APlayerController* Controller = World->GetFirstPlayerController();
	if (ACharacter* Hero = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr)
	{
		// the spawn used the checkpoint's height, which is only a hint for projected ones: stand on the real ground
		FHitResult Floor;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(KochSaveGround), false, Hero);
		const FVector From = Hero->GetActorLocation();
		if (World->LineTraceSingleByChannel(Floor, From + FVector(0.0, 0.0, KochGroundTraceUp), From - FVector(0.0, 0.0, KochGroundTraceDown), ECC_Visibility, Params))
		{
			const double HalfHeight = Hero->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			Hero->SetActorLocation(Floor.ImpactPoint + FVector(0.0, 0.0, HalfHeight + 2.0), false, nullptr, ETeleportType::TeleportPhysics);
			const UKochCheckpointSubsystem* Checkpoints = World->GetSubsystem<UKochCheckpointSubsystem>();
			if (AKochCheckpoint* Checkpoint = Checkpoints ? Checkpoints->FindCheckpointById(Run.CheckpointId) : nullptr;
				Checkpoint && Checkpoint->NeedsGroundProjection())
			{
				Checkpoint->SettleAboveFloor(Floor.ImpactPoint);
			}
		}
		Hero->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		RestoreWeapons(*Hero, Run);
	}
	if (Controller && Controller->PlayerCameraManager)
	{
		Controller->PlayerCameraManager->StartCameraFade(1.0f, 0.0f, KochRestoreFadeIn, FLinearColor::Black, false, false);
	}

	Pending.Reset();
	PendingLoadImage = nullptr;
	PendingLoadCaption = FText::GetEmpty();
	UE_LOG(LogKochSimulator, Log, TEXT("Save: restored at %s"), *Run.CheckpointId.ToString());
	OnRestored.Broadcast();
}

void UKochSaveSubsystem::RestoreWeapons(APawn& Pawn, const FKochSavedRun& Run) const
{
	AShooterCharacter* Hero = Cast<AShooterCharacter>(&Pawn);
	UKochInventoryComponent* Inventory = Hero ? Hero->GetInventory() : nullptr;
	if (!Inventory)
	{
		return;
	}
	for (const FKochSavedWeapon& Saved : Run.Weapons)
	{
		if (Saved.Slot > static_cast<uint8>(EKochItemSlot::Heavy))
		{
			continue;
		}
		const EKochItemSlot Slot = static_cast<EKochItemSlot>(Saved.Slot);
		AShooterWeapon* Weapon = Inventory->GetWeaponInSlot(Slot);
		UClass* SavedClass = Saved.WeaponClass.TryLoadClass<AShooterWeapon>();
		// the starting loadout (rifle, pistol) is already there; picked-up guns are added back put away
		if (SavedClass && (!Weapon || !Weapon->IsA(SavedClass)))
		{
			Weapon = Inventory->AddWeapon(SavedClass, /*bSelect*/ false);
		}
		if (Weapon)
		{
			Weapon->SetAmmo(Saved.Magazine, Saved.Reserve);
		}
	}
}
