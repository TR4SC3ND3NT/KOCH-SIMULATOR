// See KochCinematicSubsystem.h. Playback pattern: ULevelSequencePlayer::CreateLevelSequencePlayer with bindings set
// before Play, ForceRestoreState so a skip leaves the world as a natural end would (Epic docs, Sequencer playback).

#include "Narrative/KochCinematicSubsystem.h"
#include "Narrative/KochCinematicData.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Narrative/KochPlaytestLog.h"
#include "Save/KochSaveSubsystem.h"
#include "UI/KochCinematicWidget.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Combat/KochDamageTypes.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "LevelSequence.h"
#include "TimerManager.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "KochSimulator.h"

namespace
{
	TAutoConsoleVariable<int32> CVarKochCinematics(
		TEXT("koch.Cinematics"), 1,
		TEXT("1 = in-game cutscenes play on their story events; 0 = never (the beats run without them)."),
		ECVF_Default);

	const FName KochCinematicTriggerTag(TEXT("TriggerEvent"));
	const TCHAR* KochCinematicFolder = TEXT("/Game/KochSimulator/Narrative");
	constexpr int32 KochCinematicWidgetZOrder = 46; // above the HUD (0) and the opening overlay (45)
}

UKochCinematicSubsystem* UKochCinematicSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UKochCinematicSubsystem>() : nullptr;
}

bool UKochCinematicSubsystem::IsCinematicPlaying(const UObject* WorldContextObject)
{
	const UKochCinematicSubsystem* Cinematics = Get(WorldContextObject);
	return Cinematics && Cinematics->IsPlaying();
}

bool UKochCinematicSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochCinematicSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	IndexCinematics();
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->OnStoryEvent.AddUniqueDynamic(this, &UKochCinematicSubsystem::HandleStoryEvent);
	}
}

void UKochCinematicSubsystem::Deinitialize()
{
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->OnStoryEvent.RemoveDynamic(this, &UKochCinematicSubsystem::HandleStoryEvent);
	}
	if (SequencePlayer)
	{
		SequencePlayer->OnFinished.RemoveAll(this);
	}
	Active = nullptr;
	SequencePlayer = nullptr;
	SequenceActor = nullptr;
	Widget = nullptr;
	Super::Deinitialize();
}

void UKochCinematicSubsystem::IndexCinematics()
{
	ByEvent.Reset();
	IAssetRegistry* Registry = IAssetRegistry::Get();
	if (!Registry)
	{
		return;
	}
	// an uncooked game (-game from the editor binary) never scans the registry by itself: scan our one folder now
	// (cheap; a cooked build has the registry already and this finds nothing new)
	Registry->ScanPathsSynchronous({ FString(KochCinematicFolder) }, false);
	FARFilter Filter;
	Filter.ClassPaths.Add(UKochCinematicData::StaticClass()->GetClassPathName());
	Filter.PackagePaths.Add(FName(KochCinematicFolder));
	Filter.bRecursivePaths = true;
	TArray<FAssetData> Assets;
	Registry->GetAssets(Filter, Assets);
	for (const FAssetData& Asset : Assets)
	{
		FName Trigger;
		if (Asset.GetTagValue(KochCinematicTriggerTag, Trigger) && !Trigger.IsNone())
		{
			ByEvent.Add(Trigger, Asset.GetSoftObjectPath());
		}
	}
	UE_LOG(LogKochSimulator, Log, TEXT("Cinematics: %d indexed."), ByEvent.Num());
}

FName UKochCinematicSubsystem::GetActiveTrigger() const
{
	return Active ? Active->TriggerEvent : NAME_None;
}

bool UKochCinematicSubsystem::WouldPlayFor(FName Event) const
{
	if (CVarKochCinematics.GetValueOnGameThread() == 0 || IsPlaying() || !ByEvent.Contains(Event) || Played.Contains(Event))
	{
		return false;
	}
	// a Continue counts the save's events as this run: the finished event tells it was seen
	const UKochCinematicData* Data = Cast<UKochCinematicData>(ByEvent[Event].ResolveObject());
	if (Data && Data->bOncePerRun && !Data->FinishedEvent.IsNone())
	{
		if (const UKochSaveSubsystem* Save = UKochSaveSubsystem::Get(this); Save && Save->HasFiredEvent(Data->FinishedEvent))
		{
			return false;
		}
	}
	return true;
}

void UKochCinematicSubsystem::HandleStoryEvent(FName EventName)
{
	if (ByEvent.Contains(EventName))
	{
		// next tick: an event fired from BeginPlay (Prologue.Start) may come before the actors the scene binds exist
		GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, EventName]()
		{
			if (!PlayForEvent(EventName))
			{
				OnStateChanged.Broadcast(false, EventName); // listeners waiting for this scene (the end card) go on
			}
		}));
	}
}

bool UKochCinematicSubsystem::PlayForEvent(FName Event, FSimpleDelegate OnDone)
{
	if (!WouldPlayFor(Event))
	{
		return false;
	}
	// a short sync load: cutscenes start at discrete beats, never mid-fight
	UKochCinematicData* Data = Cast<UKochCinematicData>(ByEvent[Event].TryLoad());
	ULevelSequence* Sequence = Data ? Data->Sequence.LoadSynchronous() : nullptr;
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!Sequence || !PC)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Cinematics: %s has no sequence or no player."), *Event.ToString());
		return false;
	}
	if (Data->bOncePerRun)
	{
		if (const UKochSaveSubsystem* Save = UKochSaveSubsystem::Get(this); Save && !Data->FinishedEvent.IsNone() && Save->HasFiredEvent(Data->FinishedEvent))
		{
			return false;
		}
	}

	APawn* Pawn = PC->GetPawn();
	if (Pawn && !Data->PlayerMarkTag.IsNone())
	{
		MovePlayerToMark(*Pawn, Data->PlayerMarkTag);
	}

	FMovieSceneSequencePlaybackSettings Settings;
	Settings.bDisableMovementInput = true;
	Settings.bDisableLookAtInput = true;
	Settings.bHidePlayer = true;
	Settings.bHideHud = true;
	Settings.FinishCompletionStateOverride = Data->bKeepEndState ? EMovieSceneCompletionModeOverride::ForceKeepState
		: EMovieSceneCompletionModeOverride::ForceRestoreState;
	ALevelSequenceActor* OutActor = nullptr;
	ULevelSequencePlayer* NewPlayer = ULevelSequencePlayer::CreateLevelSequencePlayer(GetWorld(), Sequence, Settings, OutActor);
	if (!NewPlayer || !OutActor)
	{
		return false;
	}
	// real actors (the spawned boss) stand in for the sequence's tagged binding; set before Play
	if (!Data->BindingTag.IsNone() && !Data->BindingSourceTag.IsNone())
	{
		TArray<AActor*> Sources;
		UGameplayStatics::GetAllActorsWithTag(this, Data->BindingSourceTag, Sources);
		if (Sources.Num() > 0)
		{
			OutActor->SetBindingByTag(Data->BindingTag, Sources, false);
			TakeOver(Sources);
		}
	}
	else if (!Data->BindingSourceTag.IsNone())
	{
		// a cutscene double acts: the real ones wait hidden and come back where the scene leaves them
		TArray<AActor*> Sources;
		UGameplayStatics::GetAllActorsWithTag(this, Data->BindingSourceTag, Sources);
		TakeOver(Sources);
		for (AActor* Source : Sources)
		{
			Source->SetActorHiddenInGame(true);
		}
	}

	Active = Data;
	SequencePlayer = NewPlayer;
	SequenceActor = OutActor;
	PendingDone = MoveTemp(OnDone);
	Played.Add(Event);
	SequencePlayer->OnFinished.AddDynamic(this, &UKochCinematicSubsystem::HandleSequenceFinished);

	// no stray round kills him while he cannot act
	ShieldedPawn = Pawn;
	if (Pawn)
	{
		bPawnCouldBeDamaged = Pawn->CanBeDamaged();
		Pawn->SetCanBeDamaged(false);
	}

	Widget = CreateWidget<UKochCinematicWidget>(PC, UKochCinematicWidget::StaticClass());
	Widget->Setup(*Data, SequencePlayer);
	Widget->OnSkip.AddUObject(this, &UKochCinematicSubsystem::Skip);
	Widget->AddToPlayerScreen(KochCinematicWidgetZOrder);
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Widget->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
	PC->SetInputMode(Mode);
	PC->SetShowMouseCursor(false);

	OnStateChanged.Broadcast(true, Event);
	SequencePlayer->Play();
	ScheduleSounds(*Data);
	if (UKochPlaytestLog* Log = UKochPlaytestLog::Get(this))
	{
		Log->LogEvent(FString::Printf(TEXT("Cinematic.Start.%s"), *Event.ToString()));
	}
	UE_LOG(LogKochSimulator, Display, TEXT("Cinematics: %s plays %s (%.1f s)."), *Event.ToString(), *Sequence->GetName(),
		SequencePlayer->GetDuration().AsSeconds());
	return true;
}

void UKochCinematicSubsystem::MovePlayerToMark(APawn& Pawn, FName MarkTag) const
{
	TArray<AActor*> Marks;
	UGameplayStatics::GetAllActorsWithTag(this, MarkTag, Marks);
	if (Marks.Num() == 0)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Cinematics: no actor tagged %s (the mark is not loaded or not placed)."), *MarkTag.ToString());
		return;
	}
	// the mark stands on the ground (feet); the capsule centre goes half its height above
	const AActor* Mark = Marks[0];
	const ACharacter* Character = Cast<ACharacter>(&Pawn);
	const float HalfHeight = Character ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.0f;
	const FRotator Facing(0.0, Mark->GetActorRotation().Yaw, 0.0);
	// the mark's height is a hint (editor traces miss unloaded cells): stand him on the floor found near it
	FVector Feet = Mark->GetActorLocation();
	FHitResult Floor;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochCinematicMark), false, &Pawn);
	// from below a ceiling first: a storey is 3.3 m, and a trace from higher up finds the floor above
	for (const double Above : { 120.0, 300.0 })
	{
		if (GetWorld()->LineTraceSingleByChannel(Floor, Feet + FVector(0.0, 0.0, Above), Feet - FVector(0.0, 0.0, 400.0), ECC_Visibility, Params))
		{
			Feet = Floor.ImpactPoint;
			break;
		}
	}
	Pawn.TeleportTo(Feet + FVector(0.0, 0.0, HalfHeight + 2.0), Facing, false, true);
	if (AController* Controller = Pawn.GetController())
	{
		Controller->SetControlRotation(Facing);
	}
}

void UKochCinematicSubsystem::ScheduleSounds(const UKochCinematicData& Data)
{
	for (const FKochCinematicSound& Cue : Data.Sounds)
	{
		if (!Cue.Sound)
		{
			continue;
		}
		FTimerHandle& Timer = SoundTimers.AddDefaulted_GetRef();
		GetWorld()->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(this, [this, Cue]()
		{
			if (UAudioComponent* Playing = UGameplayStatics::SpawnSound2D(this, Cue.Sound, Cue.Volume, Cue.Pitch))
			{
				PlayingSounds.Add(Playing);
			}
		}), FMath::Max(0.01f, Cue.Time), false);
	}
}

void UKochCinematicSubsystem::HandleSequenceFinished()
{
	Finish(false);
}

void UKochCinematicSubsystem::Skip()
{
	Finish(true);
}

void UKochCinematicSubsystem::Finish(bool bSkipped)
{
	if (!Active || bFinishing)
	{
		return;
	}
	bFinishing = true;
	const UKochCinematicData* Data = Active;
	const FName Trigger = Data->TriggerEvent;
	if (SequencePlayer)
	{
		SequencePlayer->OnFinished.RemoveAll(this);
		if (bSkipped && SequencePlayer->IsPlaying())
		{
			if (Data->bKeepEndState)
			{
				SequencePlayer->GoToEndAndStop(); // the last frame is the state the game goes on from
			}
			else
			{
				SequencePlayer->SetCompletionModeOverride(EMovieSceneCompletionModeOverride::ForceRestoreState);
				SequencePlayer->Stop(); // restores the hidden pawn and input, like the natural end
			}
		}
	}
	if (!Data->BindingSourceTag.IsNone() && Data->BindingTag.IsNone())
	{
		for (const TWeakObjectPtr<AActor>& Weak : TakenOver)
		{
			ACharacter* Character = Cast<ACharacter>(Weak.Get());
			if (!Character)
			{
				continue;
			}
			if (!Data->BoundEndLocation.IsZero())
			{
				const float HalfHeight = Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
				Character->TeleportTo(Data->BoundEndLocation + FVector(0.0, 0.0, HalfHeight + 2.0), FRotator(0.0, Data->BoundEndYaw, 0.0), false, true);
			}
			Character->SetActorHiddenInGame(false);
		}
	}
	for (FTimerHandle& Timer : SoundTimers)
	{
		GetWorld()->GetTimerManager().ClearTimer(Timer);
	}
	SoundTimers.Reset();
	for (UAudioComponent* Sound : PlayingSounds)
	{
		if (IsValid(Sound) && Sound->IsPlaying())
		{
			Sound->FadeOut(0.4f, 0.0f);
		}
	}
	PlayingSounds.Reset();
	Release(Data->bKillBoundAtEnd);
	if (SequenceActor)
	{
		SequenceActor->Destroy();
	}
	if (Widget)
	{
		Widget->RemoveFromParent();
	}
	if (APawn* Pawn = ShieldedPawn.Get())
	{
		Pawn->SetCanBeDamaged(bPawnCouldBeDamaged);
	}
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->SetShowMouseCursor(false);
		if (PC->PlayerCameraManager && Data->FadeOutSeconds > 0.0f)
		{
			PC->PlayerCameraManager->StartCameraFade(1.0f, 0.0f, Data->FadeOutSeconds, FLinearColor::Black, false, false);
		}
	}
	const FName Finished = Data->FinishedEvent;
	FSimpleDelegate Done = MoveTemp(PendingDone);
	PendingDone.Unbind();
	Active = nullptr;
	SequencePlayer = nullptr;
	SequenceActor = nullptr;
	Widget = nullptr;
	ShieldedPawn.Reset();
	bFinishing = false;

	if (UKochPlaytestLog* Log = UKochPlaytestLog::Get(this))
	{
		Log->LogEvent(FString::Printf(TEXT("Cinematic.%s.%s"), bSkipped ? TEXT("Skipped") : TEXT("End"), *Trigger.ToString()));
	}
	OnStateChanged.Broadcast(false, Trigger);
	Done.ExecuteIfBound();
	if (!Finished.IsNone())
	{
		if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
		{
			Narrative->NotifyStoryEvent(Finished);
		}
	}
}

void UKochCinematicSubsystem::TakeOver(const TArray<AActor*>& Actors)
{
	TakenOver.Reset();
	for (AActor* Actor : Actors)
	{
		ACharacter* Character = Cast<ACharacter>(Actor);
		if (!Character)
		{
			continue;
		}
		TakenOver.Add(Character);
		if (AAIController* Brain = Cast<AAIController>(Character->GetController()))
		{
			Brain->StopMovement();
			Brain->ClearFocus(EAIFocusPriority::Gameplay);
			if (UBrainComponent* Logic = Brain->GetBrainComponent())
			{
				Logic->PauseLogic(TEXT("Cinematic"));
			}
		}
		// the sequence keys his transform and plays his clips: no gravity, anim graph or controller yaw fighting it
		// (the AI controller turns a pawn with bUseControllerRotationYaw every tick, after the sequence set its yaw)
		Character->bUseControllerRotationYaw = false;
		Character->GetCharacterMovement()->bOrientRotationToMovement = false;
		Character->GetCharacterMovement()->bUseControllerDesiredRotation = false;
		Character->GetCharacterMovement()->DisableMovement();
		Character->GetMesh()->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	}
}

void UKochCinematicSubsystem::Release(bool bKill)
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	for (const TWeakObjectPtr<AActor>& Weak : TakenOver)
	{
		ACharacter* Character = Cast<ACharacter>(Weak.Get());
		if (!Character)
		{
			continue;
		}
		if (bKill)
		{
			// from the scene's last pose: the ragdoll starts where the clip left him; the player's kill, quiet (a blade)
			UGameplayStatics::ApplyDamage(Character, 100000.0f, PC ? const_cast<APlayerController*>(PC) : nullptr, nullptr,
				UKochTakedownDamageType::StaticClass());
			continue;
		}
		Character->GetMesh()->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		// back to the class's own turning settings
		const ACharacter* Defaults = Character->GetClass()->GetDefaultObject<ACharacter>();
		Character->bUseControllerRotationYaw = Defaults->bUseControllerRotationYaw;
		if (const UCharacterMovementComponent* DefaultMove = Defaults->GetCharacterMovement())
		{
			Character->GetCharacterMovement()->bOrientRotationToMovement = DefaultMove->bOrientRotationToMovement;
			Character->GetCharacterMovement()->bUseControllerDesiredRotation = DefaultMove->bUseControllerDesiredRotation;
		}
		Character->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		if (AAIController* Brain = Cast<AAIController>(Character->GetController()))
		{
			if (UBrainComponent* Logic = Brain->GetBrainComponent())
			{
				Logic->ResumeLogic(TEXT("Cinematic"));
			}
		}
	}
	TakenOver.Reset();
}