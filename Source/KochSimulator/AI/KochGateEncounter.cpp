// See KochGateEncounter.h.

#include "AI/KochGateEncounter.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "AI/KochAlertSubsystem.h"
#include "AI/KochAwarenessComponent.h"
#include "AI/KochDifficultySubsystem.h"
#include "AI/KochEnemyCharacter.h"
#include "AI/KochNavigation.h"
#include "World/KochCheckpointSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Player/KochEquippable.h"
#include "Combat/KochStatusComponent.h"
#include "ShooterProjectile.h"
#include "ShooterWeapon.h"
#include "AIController.h"
#include "CollisionQueryParams.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"
#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/Scene.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Perception/AIPerceptionSystem.h"
#include "Perception/AISense_Sight.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	constexpr float KochGateUpdateInterval = 0.1f;    // s
	constexpr float KochGateArriveSlack = 80.0f;      // cm beyond QuestionDistance that counts as "arrived"
	constexpr float KochGateGuardNavRadius = 2500.0f; // cm of navmesh around the guard
	constexpr float KochGateRespotDistance = 120.0f;  // cm the player moves before the guard picks a new spot
	constexpr float KochGateSpotTolerance = 60.0f;    // cm; closer than this to his spot = arrived
	constexpr double KochGateMoveRetryInterval = 0.5; // s; invoker navmesh may still be building after a respawn
	constexpr float KochGateStreetSideMin = 60.0f;    // cm; spots must be this far on the street side of the gate line
	constexpr float KochGateTurnRate = 270.0f;        // deg/s when turning to face the player
	constexpr float KochGateStandSpeed = 30.0f;       // cm/s; slower = standing
	constexpr float KochGateChestHeight = 140.0f;     // cm above the ground; what the player must see of him
	// Yaw offsets (deg) from the player's view, best first: in front of him, then around him.
	constexpr float KochGateSpotYaws[] = { 0.0f, 35.0f, -35.0f, 70.0f, -70.0f, 110.0f, -110.0f, 150.0f, -150.0f, 180.0f };
	const FName KochGateRefusedEvent(TEXT("Gate.Refused"));
	const FName KochGateQuestioningEvent(TEXT("Gate.Questioning"));
	const FName KochGateWonEvent(TEXT("Gate.Won"));
	const FName KochGateFailedEvent(TEXT("Gate.Failed"));
}

AKochGateEncounter::AKochGateEncounter()
{
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	RefuseTrigger = CreateDefaultSubobject<UBoxComponent>(TEXT("RefuseTrigger"));
	RefuseTrigger->SetupAttachment(Root);
	RefuseTrigger->SetRelativeLocation(FVector(0.0, 170.0, 100.0));
	RefuseTrigger->InitBoxExtent(FVector(110.0, 160.0, 120.0));
	RefuseTrigger->SetCollisionProfileName(TEXT("Trigger"));
	RefuseTrigger->SetCanEverAffectNavigation(false);

	// Blocks pawns only: sight, bullets and the camera pass through.
	PassageBlocker = CreateDefaultSubobject<UBoxComponent>(TEXT("PassageBlocker"));
	PassageBlocker->SetupAttachment(Root);
	PassageBlocker->SetRelativeLocation(FVector(-255.0, 0.0, 150.0));
	PassageBlocker->InitBoxExtent(FVector(345.0, 15.0, 150.0));
	PassageBlocker->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	PassageBlocker->SetCollisionObjectType(ECC_WorldStatic);
	PassageBlocker->SetCollisionResponseToAllChannels(ECR_Ignore);
	PassageBlocker->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	PassageBlocker->SetCanEverAffectNavigation(false);

	StatusLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("StatusLight"));
	StatusLight->SetupAttachment(Root);
	StatusLight->SetRelativeLocation(FVector(0.0, 30.0, 130.0));
	StatusLight->SetIntensityUnits(ELightUnits::Candelas);
	StatusLight->SetIntensity(40.0f);
	StatusLight->SetAttenuationRadius(300.0f);
	StatusLight->SetCastShadows(false);
	StatusLight->SetVisibility(false);

	GuardPost = CreateDefaultSubobject<USceneComponent>(TEXT("GuardPost"));
	GuardPost->SetupAttachment(Root);
	GuardPost->SetRelativeLocation(FVector(520.0, 80.0, 100.0));

	TurnstileSpeaker = NSLOCTEXT("KochGate", "TurnstileSpeaker", "Turnstile");
	RefuseLine = NSLOCTEXT("KochGate", "RefuseLine", "ACCESS DENIED. Face not recognised. Remove face covering.");
	GuardSpeaker = NSLOCTEXT("KochGate", "GuardSpeaker", "Guard");
	ApproachLine = NSLOCTEXT("KochGate", "ApproachLine", "Hey! You, with the case. Over here. Now.");
	QuestionLines.Add(NSLOCTEXT("KochGate", "Question1", "Pass. Show me your KOCH pass."));
	QuestionLines.Add(NSLOCTEXT("KochGate", "Question2", "Take the mask off. Cameras need your face."));
	QuestionLines.Add(NSLOCTEXT("KochGate", "Question3", "And what's in the case? Open it. Slowly."));
	WarningLine = NSLOCTEXT("KochGate", "WarningLine", "Don't move. I said don't move!");
	FailLine = NSLOCTEXT("KochGate", "FailLine", "Gate to control, I've got a problem! Hands where I can see them!");
	WinObjective = NSLOCTEXT("KochGate", "WinObjective", "Get through the alley to Block C.");

	DrawDelay.Add(EKochDifficulty::Easy, 1.5f);
	DrawDelay.Add(EKochDifficulty::Medium, 1.0f);
	DrawDelay.Add(EKochDifficulty::Hard, 0.6f);
}

void AKochGateEncounter::BeginPlay()
{
	Super::BeginPlay();
	RefuseTrigger->OnComponentBeginOverlap.AddDynamic(this, &AKochGateEncounter::HandleTriggerOverlap);
	if (UKochCheckpointSubsystem* Checkpoints = UKochCheckpointSubsystem::Get(this))
	{
		RespawnHandle = Checkpoints->OnPlayerRespawned.AddUObject(this, &AKochGateEncounter::HandlePlayerRespawned);
	}
	PassageBlocker->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	SetLight(RefuseColor, false);
	SpawnGuard();
	GetWorldTimerManager().SetTimer(UpdateTimer, this, &AKochGateEncounter::Update, KochGateUpdateInterval, true);
}

void AKochGateEncounter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(UpdateTimer);
	GetWorldTimerManager().ClearTimer(DrawTimer);
	if (UKochCheckpointSubsystem* Checkpoints = UKochCheckpointSubsystem::Get(this))
	{
		Checkpoints->OnPlayerRespawned.Remove(RespawnHandle);
	}
	Super::EndPlay(EndPlayReason);
}

APawn* AKochGateEncounter::GetPlayer() const
{
	return UGameplayStatics::GetPlayerPawn(this, 0);
}

////////////////////////////////////////////////////////////////////
// Guard

void AKochGateEncounter::SpawnGuard()
{
	if (!GuardClass)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("%s: no GuardClass, the gate encounter is off."), *GetName());
		return;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	AKochEnemyCharacter* NewGuard = GetWorld()->SpawnActor<AKochEnemyCharacter>(GuardClass, GuardPost->GetComponentLocation(),
		FRotator(0.0, GuardPost->GetComponentRotation().Yaw, 0.0), Params);
	if (!NewGuard)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("%s: could not spawn the gate guard."), *GetName());
		return;
	}
	if (!NewGuard->GetController())
	{
		NewGuard->SpawnDefaultController();
	}
	NewGuard->SetCalmWalkSpeed(GuardWalkSpeed);
	NewGuard->ApplyCrowdOptimizations();
	NewGuard->SetAnchorLocation(GuardPost->GetComponentLocation());
	NewGuard->OnEnemyDamaged.AddUObject(this, &AKochGateEncounter::HandleGuardDamaged);
	NewGuard->Tags.AddUnique(FName("KochGateGuard")); // the opening cutscene binds him by this tag (UKochCinematicData::BindingSourceTag)
	UKochAwarenessComponent* Awareness = NewGuard->GetAwareness();
	Awareness->SetPassive(true);
	Awareness->OnProvoked.AddUObject(this, &AKochGateEncounter::HandleGuardProvoked);
	KochNavigation::AddInvoker(*NewGuard, KochGateGuardNavRadius);
	if (APawn* Player = GetPlayer())
	{
		// The sight sense starts with the first enemy; a player pawn that existed before is not picked up by itself.
		UAIPerceptionSystem::RegisterPerceptionStimuliSource(this, UAISense_Sight::StaticClass(), Player);
	}
	Guard = NewGuard;
}

void AKochGateEncounter::DestroyGuard()
{
	if (AKochEnemyCharacter* OldGuard = Guard.Get())
	{
		OldGuard->OnEnemyDamaged.RemoveAll(this);
		OldGuard->GetAwareness()->OnProvoked.RemoveAll(this);
		if (AController* Controller = OldGuard->GetController())
		{
			Controller->Destroy();
		}
		OldGuard->Destroy();
	}
	Guard.Reset();
}

void AKochGateEncounter::ResetApproach()
{
	bHasApproachSpot = false;
	NextMoveRetryTime = 0.0;
}

FVector AKochGateEncounter::PickApproachSpot(const APawn& Player, const AKochEnemyCharacter& CurrentGuard) const
{
	UWorld* World = GetWorld();
	const FVector PlayerLocation = Player.GetActorLocation();
	const FVector Eye = Player.GetPawnViewLocation();
	const float ViewYaw = Player.GetControlRotation().Yaw;
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const bool bUseNav = Nav && Nav->GetDefaultNavDataInstance();
	const float PlayerFeetZ = PlayerLocation.Z - Player.GetDefaultHalfHeight();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochGateSpot), false, &Player);
	Params.AddIgnoredActor(&CurrentGuard);

	for (const float Offset : KochGateSpotYaws)
	{
		FVector Spot = PlayerLocation + FRotator(0.0, ViewYaw + Offset, 0.0).Vector().GetSafeNormal2D() * QuestionDistance;
		if (GetActorTransform().InverseTransformPosition(Spot).Y < KochGateStreetSideMin)
		{
			continue; // behind the gate line: he cannot get there
		}
		float GroundZ = PlayerFeetZ;
		if (bUseNav)
		{
			FNavLocation NavSpot;
			if (!Nav->ProjectPointToNavigation(Spot, NavSpot, FVector(50.0, 50.0, 250.0)))
			{
				continue;
			}
			Spot = NavSpot.Location;
			GroundZ = Spot.Z;
		}
		// The player must see him standing there, and nothing (booth corner, rail) may sit between them.
		const FVector Chest(Spot.X, Spot.Y, GroundZ + KochGateChestHeight);
		if (World->LineTraceTestByChannel(Eye, Chest, ECC_Visibility, Params)
			|| World->LineTraceTestByChannel(PlayerLocation, FVector(Spot.X, Spot.Y, PlayerLocation.Z), ECC_Visibility, Params))
		{
			continue;
		}
		return Spot;
	}
	// Nothing clear: the near side of the player, towards the guard.
	return PlayerLocation + (CurrentGuard.GetActorLocation() - PlayerLocation).GetSafeNormal2D() * QuestionDistance;
}

void AKochGateEncounter::FollowPlayer(const APawn& Player, double Now)
{
	AKochEnemyCharacter* CurrentGuard = Guard.Get();
	if (!CurrentGuard)
	{
		return;
	}
	const FVector PlayerLocation = Player.GetActorLocation();
	if (!bHasApproachSpot || FVector::Dist2D(PlayerLocation, ApproachSpotPlayerLocation) > KochGateRespotDistance)
	{
		ApproachSpot = PickApproachSpot(Player, *CurrentGuard);
		ApproachSpotPlayerLocation = PlayerLocation;
		bHasApproachSpot = true;
	}
	CurrentGuard->SetAnchorLocation(ApproachSpot); // the awareness goal while Unaware (the StateTree walks him there)

	AAIController* Controller = Cast<AAIController>(CurrentGuard->GetController());
	if (Controller && Now >= NextMoveRetryTime && FVector::Dist2D(CurrentGuard->GetActorLocation(), ApproachSpot) > KochGateSpotTolerance
		&& Controller->GetMoveStatus() == EPathFollowingStatus::Idle)
	{
		// Not moving although he should: the path failed (navmesh around the gate not built yet). Retry, and walk
		// straight at the spot while there is still no path.
		NextMoveRetryTime = Now + KochGateMoveRetryInterval;
		if (Controller->MoveToLocation(ApproachSpot, 30.0f, false, true, true, true) == EPathFollowingRequestResult::Failed)
		{
			Controller->MoveToLocation(ApproachSpot, 30.0f, false, false, false, true);
		}
	}

	if (CurrentGuard->GetVelocity().Size2D() < KochGateStandSpeed)
	{
		const float TargetYaw = (PlayerLocation - CurrentGuard->GetActorLocation()).Rotation().Yaw;
		const float NewYaw = FMath::FixedTurn(CurrentGuard->GetActorRotation().Yaw, TargetYaw, KochGateTurnRate * KochGateUpdateInterval);
		CurrentGuard->SetActorRotation(FRotator(0.0, NewYaw, 0.0));
	}
}

////////////////////////////////////////////////////////////////////
// Flow

void AKochGateEncounter::HandleTriggerOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	const APawn* Pawn = Cast<APawn>(OtherActor);
	// the opening cutscene plays the refusal itself (and moves the hidden player past the turnstile)
	if (UKochCinematicSubsystem::IsCinematicPlaying(this) || State != EKochGateState::Idle || !Pawn || !Pawn->IsPlayerControlled() || !Guard.IsValid())
	{
		return;
	}
	SetState(EKochGateState::Refused);
	SetLight(RefuseColor, true);
	PlayGateSound(RefuseSound);
	Say(TurnstileSpeaker, RefuseLine);
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->NotifyStoryEvent(KochGateRefusedEvent);
	}
}

void AKochGateEncounter::Update()
{
	if (UKochCinematicSubsystem::IsCinematicPlaying(this))
	{
		return; // a cutscene owns the gate and its guard meanwhile
	}
	// Level stand-ins stream in with their cell: hide them whenever they show up.
	for (const TSoftObjectPtr<AActor>& Soft : ReplacedActors)
	{
		AActor* StandIn = Soft.Get();
		if (StandIn && !StandIn->IsHidden())
		{
			StandIn->SetActorHiddenInGame(true);
			StandIn->SetActorEnableCollision(false);
		}
	}

	if (bRestoredWon)
	{
		SetPassageOpen(true); // no-op for actors already open (SetActorEnableCollision skips unchanged)
	}

	AKochEnemyCharacter* CurrentGuard = Guard.Get();
	if (State == EKochGateState::Won || !CurrentGuard)
	{
		return;
	}
	if (!CurrentGuard->IsAlive())
	{
		Win(bLastHitByGun);
		return;
	}
	const UKochStatusComponent* Status = CurrentGuard->GetStatusComponent();
	if (CurrentGuard->IsBlinded() || (Status && (Status->IsSurrendered() || Status->IsDowned() || Status->IsDisarmed())))
	{
		Incapacitate(); // sprayed, hands up, on the ground or without his gun: out of the fight
		Win(false);
		return;
	}
	APawn* Player = GetPlayer();
	if (!Player)
	{
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	const double InState = Now - StateStartTime;
	const float PlayerDistance = FVector::Dist2D(Player->GetActorLocation(), GetActorLocation());
	switch (State)
	{
	case EKochGateState::Refused:
		if (InState >= RefuseToApproachDelay)
		{
			Say(GuardSpeaker, ApproachLine);
			if (AAIController* Controller = Cast<AAIController>(CurrentGuard->GetController()))
			{
				Controller->SetFocus(Player); // walks out looking at him
			}
			ResetApproach();
			SetState(EKochGateState::Approach);
		}
		break;

	case EKochGateState::Approach:
		if (PlayerDistance > GiveUpDistance)
		{
			// He left before the guard got to him: back to the post, the turnstile re-arms.
			CurrentGuard->SetAnchorLocation(GuardPost->GetComponentLocation());
			if (AAIController* Controller = Cast<AAIController>(CurrentGuard->GetController()))
			{
				Controller->ClearFocus(EAIFocusPriority::Gameplay);
			}
			SetLight(RefuseColor, false);
			SetState(EKochGateState::Idle);
			break;
		}
		FollowPlayer(*Player, Now);
		if (FVector::Dist2D(CurrentGuard->GetActorLocation(), Player->GetActorLocation()) <= QuestionDistance + KochGateArriveSlack
			|| InState >= ApproachTimeout)
		{
			SetState(EKochGateState::Questioning);
			LineIndex = 0;
			NextLineTime = Now;
			bWarned = false;
			if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
			{
				Narrative->NotifyStoryEvent(KochGateQuestioningEvent);
			}
		}
		break;

	case EKochGateState::Questioning:
		if (PlayerDistance > FailDistance)
		{
			Fail(); // walked off
			break;
		}
		if (PlayerDistance > WarnDistance && !bWarned)
		{
			bWarned = true;
			Say(GuardSpeaker, WarningLine);
			NextLineTime = FMath::Max(NextLineTime, Now + LineInterval);
		}
		FollowPlayer(*Player, Now);
		if (Now >= NextLineTime)
		{
			if (LineIndex < QuestionLines.Num())
			{
				Say(GuardSpeaker, QuestionLines[LineIndex++]);
				NextLineTime = Now + LineInterval;
			}
			else if (Now >= NextLineTime + Patience)
			{
				Fail(); // hesitated too long
			}
		}
		break;

	default:
		break;
	}
}

void AKochGateEncounter::SetState(EKochGateState NewState)
{
	State = NewState;
	StateStartTime = GetWorld()->GetTimeSeconds();
	UE_LOG(LogKochSimulator, Log, TEXT("Gate encounter: %s"), *UEnum::GetValueAsString(NewState));
}

void AKochGateEncounter::Fail()
{
	if (State == EKochGateState::Failed || State == EKochGateState::Won)
	{
		return;
	}
	SetState(EKochGateState::Failed);
	SetLight(RefuseColor, true);
	Say(GuardSpeaker, FailLine);
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->NotifyStoryEvent(KochGateFailedEvent);
	}
	const float* Delay = DrawDelay.Find(UKochDifficultySubsystem::GetCurrent(this));
	GetWorldTimerManager().SetTimer(DrawTimer, this, &AKochGateEncounter::DrawAndEngage, FMath::Max(Delay ? *Delay : 1.0f, 0.05f), false);
}

void AKochGateEncounter::DrawAndEngage()
{
	AKochEnemyCharacter* CurrentGuard = Guard.Get();
	APawn* Player = GetPlayer();
	if (State != EKochGateState::Failed || !CurrentGuard || !CurrentGuard->IsAlive() || CurrentGuard->IsBlinded() || !Player)
	{
		return;
	}
	if (AAIController* Controller = Cast<AAIController>(CurrentGuard->GetController()))
	{
		Controller->ClearFocus(EAIFocusPriority::Gameplay); // the fight tasks aim on their own
	}
	CurrentGuard->GetAwareness()->ForceEngage(Player);
	if (UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this))
	{
		Alert->RaiseAlert(EKochAlertLevel::Alarm, Player->GetActorLocation(), CurrentGuard);
	}
}

void AKochGateEncounter::Incapacitate()
{
	AKochEnemyCharacter* CurrentGuard = Guard.Get();
	if (bIncapacitated || !CurrentGuard)
	{
		return;
	}
	// Pepper spray: doubled over and out of the fight for the rest of the run.
	bIncapacitated = true;
	GetWorldTimerManager().ClearTimer(DrawTimer);
	CurrentGuard->GetAwareness()->SetPassive(true);
	CurrentGuard->SetAnchorLocation(CurrentGuard->GetActorLocation());
	if (AAIController* Controller = Cast<AAIController>(CurrentGuard->GetController()))
	{
		Controller->StopMovement();
		Controller->ClearFocus(EAIFocusPriority::Gameplay);
	}
	CurrentGuard->Crouch();
	CurrentGuard->DropWeapon(); // no pistol pointed at nothing for the rest of the run
}

void AKochGateEncounter::Win(bool bLoud)
{
	if (State == EKochGateState::Won)
	{
		return;
	}
	SetState(EKochGateState::Won);
	GetWorldTimerManager().ClearTimer(DrawTimer);
	SetPassageOpen(true);
	SetLight(OpenColor, true);
	PlayGateSound(OpenSound);
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		if (!WinObjective.IsEmpty())
		{
			Narrative->SetObjective(WinObjective);
		}
		Narrative->NotifyStoryEvent(KochGateWonEvent);
	}
	AKochEnemyCharacter* CurrentGuard = Guard.Get();
	if (bLoud)
	{
		if (UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this))
		{
			Alert->RaiseAlert(EKochAlertLevel::Alarm, CurrentGuard ? CurrentGuard->GetActorLocation() : GetActorLocation(), this);
		}
	}
	if (CurrentGuard && CurrentGuard->IsAlive())
	{
		if (AAIController* Controller = Cast<AAIController>(CurrentGuard->GetController()))
		{
			Controller->ClearFocus(EAIFocusPriority::Gameplay);
		}
	}
}

void AKochGateEncounter::RestoreWon()
{
	GetWorldTimerManager().ClearTimer(DrawTimer);
	DestroyGuard();
	SetState(EKochGateState::Won);
	SetPassageOpen(true);
	SetLight(OpenColor, true);
	bRestoredWon = true;
}

void AKochGateEncounter::ResetEncounter()
{
	GetWorldTimerManager().ClearTimer(DrawTimer);
	DestroyGuard();
	SetPassageOpen(false);
	SetLight(RefuseColor, false);
	State = EKochGateState::Idle;
	StateStartTime = GetWorld()->GetTimeSeconds();
	LineIndex = 0;
	bWarned = false;
	bLastHitByGun = false;
	bIncapacitated = false;
	ResetApproach();
	SpawnGuard();
}

////////////////////////////////////////////////////////////////////
// Events

void AKochGateEncounter::HandleGuardDamaged(AKochEnemyCharacter* Enemy, float Damage, AController* DamageInstigator, AActor* Causer)
{
	bLastHitByGun = IsGunDamage(Causer);
	if (State == EKochGateState::Won || !Enemy)
	{
		return;
	}
	if (!Enemy->IsAlive())
	{
		Win(bLastHitByGun);
		return;
	}
	if (State != EKochGateState::Failed && !Enemy->IsBlinded())
	{
		Fail(); // wounded, not stopped
	}
}

void AKochGateEncounter::HandleGuardProvoked(UKochAwarenessComponent* Source, const FVector& NoiseLocation)
{
	if (State != EKochGateState::Won && !bIncapacitated)
	{
		Fail(); // shots near the gate
	}
}

void AKochGateEncounter::HandlePlayerRespawned(APawn* NewPawn)
{
	if (State != EKochGateState::Won)
	{
		ResetEncounter();
	}
}

bool AKochGateEncounter::IsGunDamage(const AActor* Causer)
{
	if (!Causer)
	{
		return false;
	}
	if (Causer->IsA<AShooterWeapon>() || Causer->IsA<AShooterProjectile>())
	{
		return true;
	}
	if (const IKochEquippable* Item = Cast<IKochEquippable>(Causer))
	{
		const EKochItemSlot Slot = Item->GetItemSlot();
		return Slot == EKochItemSlot::Primary || Slot == EKochItemSlot::Sidearm;
	}
	return Causer->IsA<APawn>(); // UKochBallisticsSubsystem passes the shooting pawn as the causer
}

////////////////////////////////////////////////////////////////////
// Presentation

void AKochGateEncounter::SetLight(const FLinearColor& Color, bool bOn)
{
	StatusLight->SetLightColor(Color);
	StatusLight->SetVisibility(bOn);
}

void AKochGateEncounter::SetPassageOpen(bool bOpen)
{
	PassageBlocker->SetCollisionEnabled(bOpen ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
	for (const TSoftObjectPtr<AActor>& Soft : PassageActors)
	{
		if (AActor* Blocker = Soft.Get())
		{
			Blocker->SetActorEnableCollision(!bOpen);
		}
	}
}

void AKochGateEncounter::Say(const FText& Speaker, const FText& Line)
{
	if (Line.IsEmpty())
	{
		return;
	}
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->ShowSubtitle(Speaker, Line, 0.0f);
	}
}

void AKochGateEncounter::PlayGateSound(USoundBase* Sound) const
{
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, StatusLight->GetComponentLocation(), 1.0f, 1.0f, 0.0f, SoundAttenuation);
	}
}
