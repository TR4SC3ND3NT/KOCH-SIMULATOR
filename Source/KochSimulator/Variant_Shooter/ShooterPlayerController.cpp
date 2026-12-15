// Copyright Epic Games, Inc. All Rights Reserved.


#include "Variant_Shooter/ShooterPlayerController.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerStart.h"
#include "ShooterCharacter.h"
#include "ShooterBulletCounterUI.h"
#include "KochKillFeedWidget.h"
#include "KochSimulator.h"
#include "Widgets/Input/SVirtualJoystick.h"
#include "KochReviewMarksComponent.h"
#include "KochInteractionSubsystem.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerState.h"
#include "HAL/PlatformProcess.h"
#include "Combat/KochKillFeedSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Narrative/KochPlaytestLog.h"
#include "Narrative/KochStoryFlowSubsystem.h"
#include "UI/KochCardWidget.h"
#include "UI/KochGameUserSettings.h"
#include "UI/KochHUDWidget.h"
#include "UI/KochLookInputModifier.h"
#include "UI/KochPauseMenuWidget.h"
#include "UI/KochUISettings.h"
#include "UI/KochOpeningWidget.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "UI/KochWaypointWidget.h"
#include "UI/KochCreditsWidget.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "HAL/IConsoleManager.h"
#include "Camera/PlayerCameraManager.h"

#define LOCTEXT_NAMESPACE "ShooterPlayerController"

namespace
{
	const FName ControllerPlayerDiedEvent(TEXT("Player.Died"));

	// The opening scene and its text card still hold placeholder shots and TODO_LORE text; they stay off until reviewed.
	TAutoConsoleVariable<int32> CVarKochOpeningScene(
		TEXT("koch.OpeningScene"), 0,
		TEXT("1 = play the opening scene (or the intro card without it) before the prologue; 0 = fade in on the street."),
		ECVF_Default);

	constexpr float StreetFadeInSeconds = 1.5f;
}

AShooterPlayerController::AShooterPlayerController()
{
	ReviewMarks = CreateDefaultSubobject<UKochReviewMarksComponent>(TEXT("ReviewMarks"));
}

void AShooterPlayerController::BeginPlay()
{
	Super::BeginPlay();

	// Name shown in the kill feed. Without an online login the engine names the player after the machine/IP,
	// so use PlayerDisplayName (config, later the settings menu) or the OS login name.
	if (IsLocalPlayerController() && HasAuthority())
	{
		// never the OS login name (it is the player's real account name): a fixed in-game name unless one is set
		const FString Name = PlayerDisplayName.IsEmpty() ? FString(TEXT("Hero")) : PlayerDisplayName;
		if (AGameModeBase* GameMode = GetWorld()->GetAuthGameMode(); GameMode && !Name.IsEmpty())
		{
			GameMode->ChangeName(this, Name.Left(24), false);
		}
	}

	if (!IsLocalPlayerController())
	{
		return;
	}

	// saved volumes, upscaler and render scale (FOV and look settings are read live)
	UKochGameUserSettings::Get()->ApplyKochSettings(this);

	// coming from the main menu the cursor is visible and the UI has focus
	RestoreGameInput();

	if (!HUDWidget)
	{
		HUDWidget = CreateWidget<UKochHUDWidget>(this, UKochHUDWidget::StaticClass());
		HUDWidget->AddToPlayerScreen(0);
	}
	if (!WaypointWidget && UKochStoryFlowSubsystem::Get(this) && UKochStoryFlowSubsystem::Get(this)->IsActive())
	{
		WaypointWidget = CreateWidget<UKochWaypointWidget>(this, UKochWaypointWidget::StaticClass());
		WaypointWidget->AddToPlayerScreen(1);
	}

	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->OnStoryEvent.AddUniqueDynamic(this, &AShooterPlayerController::OnStoryEvent);
	}
	if (UKochKillFeedSubsystem* KillFeedSubsystem = GetWorld()->GetSubsystem<UKochKillFeedSubsystem>())
	{
		KillFeedSubsystem->OnKill.AddUniqueDynamic(this, &AShooterPlayerController::OnKillReported);
	}
	if (UKochCinematicSubsystem* Cinematics = UKochCinematicSubsystem::Get(this))
	{
		CinematicHandle = Cinematics->OnStateChanged.AddUObject(this, &AShooterPlayerController::OnCinematicStateChanged);
	}
	if (UKochStoryFlowSubsystem* Flow = UKochStoryFlowSubsystem::Get(this))
	{
		Flow->OnCardRequested.AddUObject(this, &AShooterPlayerController::ShowStoryCard);
		if (Flow->ConsumeIntro())
		{
			if (CVarKochOpeningScene.GetValueOnGameThread() != 0)
			{
				// the opening scene tells the setup; the text card is the fallback when the sequence is missing
				if (!PlayOpening())
				{
					ShowStoryCard(EKochStoryCard::Intro);
				}
			}
			else
			{
				if (PlayerCameraManager)
				{
					PlayerCameraManager->StartCameraFade(1.0f, 0.0f, StreetFadeInSeconds, FLinearColor::Black, false, false);
				}
				Flow->IntroFinished();
			}
		}
		else
		{
			Flow->IntroFinished();
		}
	}
}

void AShooterPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UKochCinematicSubsystem* Cinematics = GetWorld() ? UKochCinematicSubsystem::Get(this) : nullptr)
	{
		Cinematics->OnStateChanged.Remove(CinematicHandle);
	}
	if (UKochStoryFlowSubsystem* Flow = UKochStoryFlowSubsystem::Get(this))
	{
		Flow->OnCardRequested.RemoveAll(this);
	}
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->OnStoryEvent.RemoveDynamic(this, &AShooterPlayerController::OnStoryEvent);
	}
	if (UKochKillFeedSubsystem* KillFeedSubsystem = GetWorld() ? GetWorld()->GetSubsystem<UKochKillFeedSubsystem>() : nullptr)
	{
		KillFeedSubsystem->OnKill.RemoveDynamic(this, &AShooterPlayerController::OnKillReported);
	}
	Super::EndPlay(EndPlayReason);
}

void AShooterPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	// only add IMCs for local player controllers
	if (IsLocalPlayerController())
	{
		// add the input mapping contexts; look mappings get the sensitivity/invert modifier on transient copies
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			for (UInputMappingContext* Context : TunedMappingContexts)
			{
				Subsystem->RemoveMappingContext(Context);
			}
			TunedMappingContexts.Reset();

			auto AddContexts = [this, Subsystem](const TArray<UInputMappingContext*>& Contexts)
			{
				for (UInputMappingContext* CurrentContext : Contexts)
				{
					if (UInputMappingContext* Tuned = UKochLookInputModifier::MakeTunedCopy(CurrentContext, this))
					{
						Subsystem->AddMappingContext(Tuned, 0);
						TunedMappingContexts.Add(Tuned);
					}
				}
			};
			AddContexts(DefaultMappingContexts);

			// only add these IMCs if we're not using mobile touch input
			if (!ShouldUseTouchControls())
			{
				AddContexts(MobileExcludedMappingContexts);
			}
		}

		if (ShouldUseTouchControls())
		{
			// spawn the mobile controls widget
			MobileControlsWidget = CreateWidget<UUserWidget>(this, MobileControlsWidgetClass);

			if (MobileControlsWidget)
			{
				// add the controls to the player screen
				MobileControlsWidget->AddToPlayerScreen(0);

			} else {

				UE_LOG(LogKochSimulator, Error, TEXT("Could not spawn mobile controls widget."));

			}
		}

		// review marks: raw keys that do not consume the press, so LMB still reaches the pawn's IA_Shoot
		InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AShooterPlayerController::OnReviewClick).bConsumeInput = false;
		InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AShooterPlayerController::OnReviewRightClick).bConsumeInput = false;

		// interaction prompt: E uses what the HUD shows (staff: talk)
		InputComponent->BindKey(EKeys::E, IE_Pressed, this, &AShooterPlayerController::OnInteractKey).bConsumeInput = false;

		// pause menu: Esc (packaged / standalone; in PIE the editor takes Esc to stop), P anywhere, gamepad Start.
		// Must run while paused to close the menu again.
		for (const FKey& PauseKey : { EKeys::Escape, EKeys::P, EKeys::Gamepad_Special_Right })
		{
			InputComponent->BindKey(PauseKey, IE_Pressed, this, &AShooterPlayerController::TogglePause).bExecuteWhenPaused = true;
		}

		// kill feed: survives pawn respawns, so it is created once per local controller
		if (!KillFeed)
		{
			KillFeed = CreateWidget<UKochKillFeedWidget>(this, KillFeedClass ? KillFeedClass.Get() : UKochKillFeedWidget::StaticClass());
			if (KillFeed)
			{
				KillFeed->AddToPlayerScreen(1);
			}
		}

		// the template bullet counter is replaced by the KOCH HUD unless asked for
		if (bUseLegacyBulletCounter && !BulletCounterUI)
		{
			BulletCounterUI = CreateWidget<UShooterBulletCounterUI>(this, BulletCounterUIClass);

			if (BulletCounterUI)
			{
				BulletCounterUI->AddToPlayerScreen(0);

			} else {

				UE_LOG(LogKochSimulator, Error, TEXT("Could not spawn bullet counter widget."));

			}
		}
	}
}

void AShooterPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	// subscribe to the pawn's OnDestroyed delegate
	InPawn->OnDestroyed.AddDynamic(this, &AShooterPlayerController::OnPawnDestroyed);

	// a new (or revived) body: the death screen goes away
	bDeathHandled = false;
	LastDeathCause = FText::GetEmpty();
	if (HUDWidget)
	{
		HUDWidget->HideDeath();
	}

	// is this a shooter character?
	if (AShooterCharacter* ShooterCharacter = Cast<AShooterCharacter>(InPawn))
	{
		// add the player tag
		ShooterCharacter->Tags.Add(PlayerPawnTag);

		// set the team
		ShooterCharacter->SetTeam(TeamByte);

		// subscribe to the pawn's delegates
		ShooterCharacter->OnBulletCountUpdated.AddDynamic(this, &AShooterPlayerController::OnBulletCountUpdated);
		ShooterCharacter->OnDamaged.AddDynamic(this, &AShooterPlayerController::OnPawnDamaged);

		// force update the life bar
		ShooterCharacter->OnDamaged.Broadcast(1.0f);
	}
}

void AShooterPlayerController::OnPawnDestroyed(AActor* DestroyedActor)
{
	// reset the bullet counter HUD
	if (IsValid(BulletCounterUI))
	{
		BulletCounterUI->BP_UpdateBulletCounter(0, 0);
	}
	if (HUDWidget)
	{
		HUDWidget->SetAmmo(0, 0);
	}

	AActor* Start = nullptr;
	if (TeamByte < TeamTags.Num())
	{
		// find the player start
		TArray<AActor*> ActorList;
		UGameplayStatics::GetAllActorsOfClassWithTag(GetWorld(), APlayerStart::StaticClass(), TeamTags[TeamByte], ActorList);

		if (ActorList.Num() > 0)
		{
			// select a random player start
			Start = ActorList[FMath::RandRange(0, ActorList.Num() - 1)];
		}
	}

	// maps without team-tagged starts (the KOCH maps): respawn where the game mode would start the player
	AGameModeBase* GameMode = GetWorld()->GetAuthGameMode();
	if (!Start && GameMode)
	{
		Start = GameMode->ChoosePlayerStart(this);
	}
	if (!Start)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("No PlayerStart to respawn at."));
		return;
	}

	// spawn a character at the player start
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	if (AShooterCharacter* RespawnedCharacter = GetWorld()->SpawnActor<AShooterCharacter>(CharacterClass, Start->GetActorTransform(), SpawnParams))
	{
		// possess the character
		Possess(RespawnedCharacter);
		UE_LOG(LogKochSimulator, Log, TEXT("Player respawned at %s"), *Start->GetName());
	}
}

void AShooterPlayerController::OnBulletCountUpdated(int32 MagazineSize, int32 Bullets)
{
	// update the UI
	if (BulletCounterUI)
	{
		BulletCounterUI->BP_UpdateBulletCounter(MagazineSize, Bullets);
	}
	if (HUDWidget)
	{
		HUDWidget->SetAmmo(MagazineSize, Bullets);
	}
}

void AShooterPlayerController::ShowHitMarker(bool bKill)
{
	if (HUDWidget)
	{
		HUDWidget->ShowHitMarker(bKill);
	}
}

void AShooterPlayerController::OnPawnDamaged(float LifePercent)
{
	if (IsValid(BulletCounterUI))
	{
		BulletCounterUI->BP_Damaged(LifePercent);
	}
	if (HUDWidget)
	{
		HUDWidget->SetHealth(LifePercent);
	}
	if (LifePercent <= 0.0f)
	{
		HandlePlayerDeath(true);
	}
}

void AShooterPlayerController::OnKillReported(const FKochKillInfo& Kill)
{
	// arrives just before the player's Die(): remember who did it for the death screen
	if (Kill.bVictimIsPlayer)
	{
		LastDeathCause = Kill.KillerName.IsEmpty() ? FText::GetEmpty() : FText::Format(LOCTEXT("KilledBy", "Killed by {0}"), Kill.KillerName);
	}
}

void AShooterPlayerController::OnStoryEvent(FName EventName)
{
	if (EventName == ControllerPlayerDiedEvent)
	{
		HandlePlayerDeath(false);
	}
}

void AShooterPlayerController::HandlePlayerDeath(bool bNotifyStory)
{
	if (bDeathHandled)
	{
		return;
	}
	bDeathHandled = true;
	if (HUDWidget)
	{
		HUDWidget->ShowDeath(LastDeathCause);
	}
	// the controller is the one place that sees every player death; it reports the story event unless someone did
	if (bNotifyStory)
	{
		if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
		{
			Narrative->NotifyStoryEvent(ControllerPlayerDiedEvent);
		}
	}
}

void AShooterPlayerController::TogglePause()
{
	if (Card)
	{
		return; // cards own the input until they close
	}
	if (PauseMenu)
	{
		if (!PauseMenu->IsInSettings())
		{
			ClosePauseMenu();
		}
		return;
	}
	OpenPauseMenu();
}

void AShooterPlayerController::OpenPauseMenu()
{
	if (!SetPause(true))
	{
		return;
	}
	PauseMenu = CreateWidget<UKochPauseMenuWidget>(this, UKochPauseMenuWidget::StaticClass());
	PauseMenu->OnResume.AddUObject(this, &AShooterPlayerController::ClosePauseMenu);
	PauseMenu->OnMainMenu.AddUObject(this, &AShooterPlayerController::ReturnToMainMenu);
	PauseMenu->AddToPlayerScreen(20);

	// game and UI: unhandled keys (Esc / P) still reach TogglePause
	FInputModeGameAndUI Mode;
	Mode.SetWidgetToFocus(PauseMenu->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	Mode.SetHideCursorDuringCapture(false);
	SetInputMode(Mode);
	SetShowMouseCursor(true);
	PauseMenu->FocusDefault();

	if (UKochPlaytestLog* Log = UKochPlaytestLog::Get(this))
	{
		Log->LogEvent(TEXT("Pause"));
	}
}

void AShooterPlayerController::ClosePauseMenu()
{
	if (!PauseMenu)
	{
		return;
	}
	PauseMenu->RemoveFromParent();
	PauseMenu = nullptr;
	SetPause(false);
	RestoreGameInput();

	if (UKochPlaytestLog* Log = UKochPlaytestLog::Get(this))
	{
		Log->LogEvent(TEXT("Resume"));
	}
}

void AShooterPlayerController::ReturnToMainMenu()
{
	if (UKochPlaytestLog* Log = UKochPlaytestLog::Get(this))
	{
		Log->LogEvent(TEXT("Menu.Return"));
	}
	UGameplayStatics::OpenLevelBySoftObjectPtr(this, GetDefault<UKochUISettings>()->MainMenuMap);
}

void AShooterPlayerController::ShowStoryCard(EKochStoryCard StoryCard)
{
	if (Card)
	{
		return;
	}
	if (PauseMenu)
	{
		PauseMenu->RemoveFromParent();
		PauseMenu = nullptr;
	}

	FText Title, Body;
	UKochStoryFlowSubsystem::GetCardText(StoryCard, Title, Body);
	ShownCard = StoryCard;
	Card = CreateWidget<UKochCardWidget>(this, UKochCardWidget::StaticClass());
	// seconds before a key can close it, then auto-close (0 = waits): the intro waits for the reader
	const bool bIntro = StoryCard == EKochStoryCard::Intro;
	Card->Setup(Title, Body, bIntro ? 2.0f : 3.0f, bIntro ? 0.0f : 12.0f);
	Card->OnFinished.AddUObject(this, &AShooterPlayerController::OnStoryCardFinished);
	Card->AddToPlayerScreen(50);

	SetPause(true);
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Card->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
	SetInputMode(Mode);
	SetShowMouseCursor(false);
}

void AShooterPlayerController::OnStoryCardFinished()
{
	if (!Card)
	{
		return;
	}
	Card->RemoveFromParent();
	Card = nullptr;

	if (ShownCard == EKochStoryCard::PrologueEnd)
	{
		// end card -> credits (still paused, input stays with the UI) -> main menu
		UKochCreditsWidget* Credits = CreateWidget<UKochCreditsWidget>(this, UKochCreditsWidget::StaticClass());
		Credits->OnFinished.AddUObject(this, &AShooterPlayerController::ReturnToMainMenu);
		Credits->AddToPlayerScreen(50);
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(Credits->TakeWidget());
		SetInputMode(Mode);
		return;
	}
	SetPause(false);
	RestoreGameInput();
	if (UKochStoryFlowSubsystem* Flow = UKochStoryFlowSubsystem::Get(this))
	{
		Flow->IntroFinished();
	}
}

bool AShooterPlayerController::PlayOpening()
{
	ULevelSequence* Sequence = Cast<ULevelSequence>(GetDefault<UKochUISettings>()->OpeningSequence.LoadSynchronous());
	if (!Sequence)
	{
		return false;
	}
	FMovieSceneSequencePlaybackSettings Settings;
	Settings.bDisableMovementInput = true;
	Settings.bDisableLookAtInput = true;
	Settings.bHidePlayer = true;
	Settings.bHideHud = true;
	ALevelSequenceActor* SequenceActor = nullptr;
	OpeningPlayer = ULevelSequencePlayer::CreateLevelSequencePlayer(GetWorld(), Sequence, Settings, SequenceActor);
	if (!OpeningPlayer)
	{
		return false;
	}
	OpeningActor = SequenceActor;
	OpeningPlayer->OnFinished.AddDynamic(this, &AShooterPlayerController::OnOpeningFinished);

	OpeningWidget = CreateWidget<UKochOpeningWidget>(this, UKochOpeningWidget::StaticClass());
	OpeningWidget->SetSceneLength(OpeningPlayer->GetDuration().AsSeconds());
	OpeningWidget->OnSkip.AddUObject(this, &AShooterPlayerController::OnOpeningFinished);
	OpeningWidget->AddToPlayerScreen(45);
	if (HUDWidget)
	{
		HUDWidget->SetVisibility(ESlateVisibility::Collapsed);
	}

	// keys go to the overlay (any key skips); the world keeps running so the sequence plays
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(OpeningWidget->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
	SetInputMode(Mode);
	SetShowMouseCursor(false);

	OpeningPlayer->Play();
	if (UKochPlaytestLog* Log = UKochPlaytestLog::Get(this))
	{
		Log->LogEvent(TEXT("Opening.Start"));
	}
	return true;
}

void AShooterPlayerController::OnOpeningFinished()
{
	if (!OpeningPlayer)
	{
		return;
	}
	ULevelSequencePlayer* SequencePlayer = OpeningPlayer;
	OpeningPlayer = nullptr;
	const bool bSkipped = SequencePlayer->IsPlaying();
	SequencePlayer->OnFinished.RemoveAll(this);
	if (bSkipped)
	{
		SequencePlayer->Stop(); // restores the hidden pawn and input, like the natural end
	}
	if (OpeningActor)
	{
		OpeningActor->Destroy();
		OpeningActor = nullptr;
	}
	if (OpeningWidget)
	{
		OpeningWidget->RemoveFromParent();
		OpeningWidget = nullptr;
	}
	if (HUDWidget)
	{
		HUDWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	RestoreGameInput();
	if (UKochPlaytestLog* Log = UKochPlaytestLog::Get(this))
	{
		Log->LogEvent(bSkipped ? TEXT("Opening.Skipped") : TEXT("Opening.End"));
	}
	if (UKochStoryFlowSubsystem* Flow = UKochStoryFlowSubsystem::Get(this))
	{
		Flow->IntroFinished();
	}
}

void AShooterPlayerController::RestoreGameInput()
{
	SetInputMode(FInputModeGameOnly());
	SetShowMouseCursor(false);
}

void AShooterPlayerController::OnCinematicStateChanged(bool bPlaying, FName TriggerEvent)
{
	if (HUDWidget)
	{
		HUDWidget->SetVisibility(bPlaying ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (KillFeed)
	{
		KillFeed->SetVisibility(bPlaying ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (WaypointWidget)
	{
		WaypointWidget->SetVisibility(bPlaying ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void AShooterPlayerController::OnInteractKey()
{
	if (UKochInteractionSubsystem* Interaction = UKochInteractionSubsystem::Get(this))
	{
		Interaction->Interact();
	}
}

void AShooterPlayerController::OnReviewRightClick()
{
	const AShooterCharacter* ShooterCharacter = Cast<AShooterCharacter>(GetPawn());
	if (!ShooterCharacter || !ShooterCharacter->HasWeaponDrawn())
	{
		ReviewMarks->RemoveLastMark();
	}
}

void AShooterPlayerController::OnReviewClick()
{
	const AShooterCharacter* ShooterCharacter = Cast<AShooterCharacter>(GetPawn());
	if (!ShooterCharacter || !ShooterCharacter->HasWeaponDrawn())
	{
		ReviewMarks->AddMark();
	}
}

bool AShooterPlayerController::ShouldUseTouchControls() const
{
	// are we on a mobile platform? Should we force touch?
	return SVirtualJoystick::ShouldDisplayTouchInterface() || bForceTouchControls;
}

void AShooterPlayerController::SetTeam(uint8 Team)
{
	TeamByte = Team;

	// if we already have a pawn, set its team
	if (AShooterCharacter* ShooterCharacter = Cast<AShooterCharacter>(GetPawn()))
	{
		ShooterCharacter->SetTeam(Team);
	}
}

#undef LOCTEXT_NAMESPACE
