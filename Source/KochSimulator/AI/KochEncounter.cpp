// See KochEncounter.h.

#include "AI/KochEncounter.h"
#include "AI/KochAwarenessComponent.h"
#include "AI/KochEnemyCharacter.h"
#include "AI/KochNavigation.h"
#include "AI/KochPopulationSubsystem.h"
#include "Combat/KochHealthComponent.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Save/KochSaveSubsystem.h"
#include "World/KochCheckpointSubsystem.h"
#include "UI/KochVictoryWidget.h"
#include "Kismet/GameplayStatics.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	constexpr float EncounterTick = 0.5f;            // s
	constexpr float EncounterMinDistance = 450.0f;   // cm: nobody appears in the player's face
	constexpr double EncounterStragglerTime = 50.0;  // s into a wave: the last ones out of sight stop holding it up
	constexpr float EncounterSlowMotion = 0.25f;
	constexpr float EncounterSlowSeconds = 1.6f;     // real s
	constexpr float EncounterRestartDelay = 4.0f;    // s after a death, for fights that start on an event
	const FName EncounterDeadTag(TEXT("Dead"));
	// the director and the music treat these as "a boss fight is on / over" (no hordes meanwhile, boss stem)
	constexpr double EncounterFloorHeight = 250.0; // cm: closer in height is the same floor
	const FName EncounterBossOn(TEXT("Boss.Start"));
	const FName EncounterBossOff(TEXT("Boss.Aborted"));
}

AKochEncounter::AKochEncounter()
{
	PrimaryActorTick.bCanEverTick = false;
	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	Trigger->InitBoxExtent(FVector(300.0, 300.0, 150.0));
	Trigger->SetCollisionProfileName(TEXT("Trigger"));
	Trigger->SetCanEverAffectNavigation(false);
	RootComponent = Trigger;
}

void AKochEncounter::BeginPlay()
{
	Super::BeginPlay();
	Trigger->OnComponentBeginOverlap.AddDynamic(this, &AKochEncounter::HandleOverlap);
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->OnStoryEvent.AddDynamic(this, &AKochEncounter::HandleStoryEvent);
	}
	if (UKochCheckpointSubsystem* Checkpoints = UKochCheckpointSubsystem::Get(this))
	{
		RespawnHandle = Checkpoints->OnPlayerRespawned.AddUObject(this, &AKochEncounter::HandlePlayerRespawned);
	}
	const UKochSaveSubsystem* Save = UKochSaveSubsystem::Get(this);
	bWon = Save && !WonEvent.IsNone() && Save->HasFiredEvent(WonEvent);
	if (!bWon && Save && !StartEvent.IsNone() && Save->HasFiredEvent(StartEvent))
	{
		// saved between its start and its end: it starts over
		GetWorldTimerManager().SetTimer(RestartTimer, this, &AKochEncounter::TryStart, EncounterRestartDelay, false);
	}
}

void AKochEncounter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(UpdateTimer);
	GetWorldTimerManager().ClearTimer(RestartTimer);
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->OnStoryEvent.RemoveDynamic(this, &AKochEncounter::HandleStoryEvent);
	}
	if (UKochCheckpointSubsystem* Checkpoints = UKochCheckpointSubsystem::Get(this))
	{
		Checkpoints->OnPlayerRespawned.Remove(RespawnHandle);
	}
	Super::EndPlay(EndPlayReason);
}

APawn* AKochEncounter::GetPlayer() const
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	return Pawn && !Pawn->ActorHasTag(EncounterDeadTag) ? Pawn : nullptr;
}

void AKochEncounter::HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	const APawn* Pawn = Cast<APawn>(OtherActor);
	if (Pawn && Pawn->IsPlayerControlled() && StartEvent.IsNone())
	{
		TryStart();
	}
}

void AKochEncounter::HandleStoryEvent(FName EventName)
{
	if (EventName == StartEvent && !StartEvent.IsNone())
	{
		TryStart();
	}
	else if (EventName == RequiredEvent && StartEvent.IsNone())
	{
		// he may already stand inside when it opens
		if (const APawn* Player = GetPlayer(); Player && Trigger->IsOverlappingActor(Player))
		{
			TryStart();
		}
	}
}

void AKochEncounter::TryStart()
{
	APawn* Player = GetPlayer();
	if (bRunning || bWon || !Player)
	{
		return;
	}
	const UKochSaveSubsystem* Save = UKochSaveSubsystem::Get(this);
	if (!RequiredEvent.IsNone() && !(Save && Save->HasFiredEvent(RequiredEvent)))
	{
		return;
	}
	bRunning = true;
	bBossSpawned = false;
	WaveIndex = 0;
	ToSpawn = Waves.IsValidIndex(0) ? Waves[0] : 0;
	WaveStart = GetWorld()->GetTimeSeconds();
	NextHelpers = WaveStart + HelperInterval;
	if (UKochPopulationSubsystem* Population = UKochPopulationSubsystem::Get(this))
	{
		Population->ClearGuardsNear(Player->GetActorLocation(), ClearRadius); // its own crowd, not two
		Population->HoldSpawning(true);
	}
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		if (!StartObjective.IsEmpty())
		{
			Narrative->SetObjective(StartObjective);
		}
		Narrative->NotifyStoryEvent(EncounterBossOn);
	}
	GetWorldTimerManager().SetTimer(UpdateTimer, this, &AKochEncounter::Update, EncounterTick, true);
	UE_LOG(LogKochSimulator, Display, TEXT("Encounter: %s started."), *GetName());
}

bool AKochEncounter::PickSpawnPoint(const APawn& Player, FVector& OutSpot) const
{
	const FVector Eye = Player.GetPawnViewLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochEncounterSight), false, &Player);
	float BestScore = -1.0f;
	for (const FVector& Spot : SpawnPoints)
	{
		const float Distance = static_cast<float>(FVector::Dist(Spot, Player.GetActorLocation()));
		if (Distance < EncounterMinDistance)
		{
			continue;
		}
		const bool bHidden = GetWorld()->LineTraceTestByChannel(Eye, Spot + FVector(0.0, 0.0, 120.0), ECC_Visibility, Params);
		// hidden spots first, near ones before far ones, with some luck so they do not queue at one door
		const float Score = (bHidden ? 10.0f : 0.0f) + 1000.0f / Distance + FMath::FRand() * 1.5f;
		if (Score > BestScore)
		{
			BestScore = Score;
			OutSpot = Spot;
		}
	}
	return BestScore >= 0.0f;
}

AKochEnemyCharacter* AKochEncounter::SpawnAt(TSubclassOf<AKochEnemyCharacter> Class, const FVector& Spot, APawn& Player) const
{
	if (!Class)
	{
		return nullptr;
	}
	const float HalfHeight = Class->GetDefaultObject<AKochEnemyCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	FVector Feet = Spot;
	FHitResult Floor;
	if (GetWorld()->LineTraceSingleByChannel(Floor, Spot + FVector(0.0, 0.0, 120.0), Spot - FVector(0.0, 0.0, 400.0), ECC_Visibility,
		FCollisionQueryParams(SCENE_QUERY_STAT(KochEncounterFloor), false, &Player)))
	{
		Feet = Floor.ImpactPoint;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	const FRotator Facing(0.0, (Player.GetActorLocation() - Feet).Rotation().Yaw, 0.0);
	AKochEnemyCharacter* Enemy = GetWorld()->SpawnActor<AKochEnemyCharacter>(Class, Feet + FVector(0.0, 0.0, HalfHeight + 5.0), Facing, Params);
	if (!Enemy)
	{
		return nullptr;
	}
	if (!Enemy->GetController())
	{
		Enemy->SpawnDefaultController();
	}
	Enemy->ApplyCrowdOptimizations();
	KochNavigation::AddInvoker(*Enemy, 2500.0f);
	Enemy->GetAwareness()->ReceiveCallout(&Player, Player.GetActorLocation(), Player.GetVelocity(), GetWorld()->GetTimeSeconds());
	return Enemy;
}

void AKochEncounter::Update()
{
	APawn* Player = GetPlayer();
	if (!Player || UKochCinematicSubsystem::IsCinematicPlaying(this))
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this);

	if (BossClass && !bBossSpawned)
	{
		FVector Spot = GetActorLocation();
		double Farthest = -1.0;
		for (const FVector& Point : BossPoints)
		{
			if (const double Distance = FVector::Dist(Point, Player->GetActorLocation()); Distance > Farthest)
			{
				Farthest = Distance;
				Spot = Point;
			}
		}
		if (AKochEnemyCharacter* NewBoss = SpawnAt(BossClass, Spot, *Player))
		{
			NewBoss->MakeBoss(BossName, BossHealthScale);
			Boss = NewBoss;
			bBossSpawned = true;
			bBossFell = false;
			if (UKochCinematicSubsystem* Cinematics = UKochCinematicSubsystem::Get(this); Cinematics && !BossIntroEvent.IsNone())
			{
				Cinematics->PlayForEvent(BossIntroEvent);
			}
			if (Narrative && !BossLine.IsEmpty())
			{
				Narrative->ShowSubtitle(BossName, BossLine, 0.0f);
			}
			UE_LOG(LogKochSimulator, Display, TEXT("Encounter: boss %s."), *NewBoss->GetName());
		}
	}
	const AKochEnemyCharacter* Chief = Boss.Get();
	const bool bBossAlive = Chief && Chief->IsAlive();
	if (Narrative && bBossSpawned)
	{
		if (bBossAlive)
		{
			const UKochHealthComponent* Health = Chief->GetHealthComponent();
			Narrative->SetBossHealth(BossName, Health->GetHealth() / FMath::Max(1.0f, Health->GetMaxHealth()));
		}
		else
		{
			Narrative->HideBossHealth();
			if (!bBossFell)
			{
				CelebrateBoss();
			}
		}
	}
	if (bBossAlive && Helpers > 0 && Now >= NextHelpers)
	{
		NextHelpers = Now + HelperInterval;
		ToSpawn = FMath::Max(ToSpawn, Helpers);
	}

	Alive.RemoveAll([](const TWeakObjectPtr<AKochEnemyCharacter>& Enemy) { return !Enemy.IsValid() || !Enemy->IsAlive(); });
	if (ToSpawn > 0 && Alive.Num() < MaxAlive && !WaveClasses.IsEmpty())
	{
		FVector Spot;
		if (PickSpawnPoint(*Player, Spot))
		{
			if (AKochEnemyCharacter* Enemy = SpawnAt(WaveClasses[FMath::RandHelper(WaveClasses.Num())], Spot, *Player))
			{
				Alive.Add(Enemy);
				--ToSpawn;
			}
		}
	}

	// someone stuck behind a desk must not lock the route
	if (ToSpawn == 0 && Alive.Num() > 0 && Now - WaveStart > EncounterStragglerTime)
	{
		for (const TWeakObjectPtr<AKochEnemyCharacter>& Weak : Alive)
		{
			AKochEnemyCharacter* Enemy = Weak.Get();
			if (Enemy && !Enemy->WasRecentlyRendered(1.0f) && Enemy->GetVelocity().SizeSquared2D() < 100.0)
			{
				if (AController* Brain = Enemy->GetController())
				{
					Brain->Destroy();
				}
				Enemy->Destroy();
			}
		}
	}

	if (bBossFell && Now < WinAt)
	{
		return; // let him fall
	}
	if (ToSpawn > 0 || Alive.Num() > 0 || bBossAlive || (BossClass && !bBossSpawned))
	{
		return;
	}
	if (Waves.IsValidIndex(WaveIndex + 1))
	{
		ToSpawn = Waves[++WaveIndex];
		WaveStart = Now;
		return;
	}
	Win();
}

void AKochEncounter::CelebrateBoss()
{
	bBossFell = true;
	ToSpawn = 0;
	WaveIndex = Waves.Num();
	WinAt = GetWorld()->GetTimeSeconds() + 3.2;
	// his helpers fall with him, and so does a guard of the campus who walked in: nobody stands beside the hero in the scene after it
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	for (TActorIterator<AKochEnemyCharacter> It(GetWorld()); It; ++It)
	{
		const bool bHere = Player && FVector::Dist2D(It->GetActorLocation(), Player->GetActorLocation()) < ClearRadius
			&& FMath::Abs(It->GetActorLocation().Z - Player->GetActorLocation().Z) < EncounterFloorHeight;
		if (It->IsAlive() && (bHere || Alive.Contains(*It)))
		{
			UGameplayStatics::ApplyDamage(*It, 100000.0f, nullptr, this, nullptr);
		}
	}
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (UKochVictoryWidget* Banner = CreateWidget<UKochVictoryWidget>(PC, UKochVictoryWidget::StaticClass()))
		{
			Banner->Show(BossName);
		}
	}
	UGameplayStatics::SetGlobalTimeDilation(this, EncounterSlowMotion);
	FTimerHandle Normal;
	GetWorldTimerManager().SetTimer(Normal, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		UGameplayStatics::SetGlobalTimeDilation(this, 1.0f);
	}), EncounterSlowSeconds * EncounterSlowMotion, false);
}

void AKochEncounter::Win()
{
	bWon = true;
	Stop();
	UE_LOG(LogKochSimulator, Display, TEXT("Encounter: %s won."), *GetName());
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		if (!WonObjective.IsEmpty())
		{
			Narrative->SetObjective(WonObjective);
		}
		if (!WonEvent.IsNone())
		{
			Narrative->NotifyStoryEvent(WonEvent);
		}
	}
}

void AKochEncounter::Stop()
{
	bRunning = false;
	ToSpawn = 0;
	GetWorldTimerManager().ClearTimer(UpdateTimer);
	if (UKochPopulationSubsystem* Population = UKochPopulationSubsystem::Get(this))
	{
		Population->HoldSpawning(false);
	}
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->HideBossHealth();
		Narrative->NotifyStoryEvent(EncounterBossOff);
	}
}

void AKochEncounter::HandlePlayerRespawned(APawn* NewPawn)
{
	if (!bRunning)
	{
		return;
	}
	Alive.Add(Boss);
	for (const TWeakObjectPtr<AKochEnemyCharacter>& Weak : Alive)
	{
		if (AKochEnemyCharacter* Enemy = Weak.Get(); Enemy && Enemy->IsAlive())
		{
			if (AController* Brain = Enemy->GetController())
			{
				Brain->Destroy();
			}
			Enemy->Destroy();
		}
	}
	Alive.Reset();
	Boss.Reset();
	Stop();
	// a box waits for him to walk in again; he may have respawned inside it, and an event does not come twice
	if (!StartEvent.IsNone() || (NewPawn && Trigger->IsOverlappingActor(NewPawn)))
	{
		GetWorldTimerManager().SetTimer(RestartTimer, this, &AKochEncounter::TryStart, EncounterRestartDelay, false);
	}
}
