// See KochBossArena.h.

#include "AI/KochBossArena.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "AI/KochBoss.h"
#include "AI/KochK9.h"
#include "AI/KochPopulationSubsystem.h"
#include "World/KochCheckpointSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "CollisionQueryParams.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "NavigationSystem.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	TAutoConsoleVariable<int32> CVarKochBoss(
		TEXT("koch.Boss"), 1,
		TEXT("1: the boss fight runs when the player enters the boss arena (part of the run since the full-game branch); 0: off."),
		ECVF_Default);

	const FName KochArenaBossIntro(TEXT("Boss.Intro"));   // cutscene trigger (UKochCinematicSubsystem)
	const FName KochArenaBossTag(TEXT("KochBoss"));       // the intro cutscene binds the real boss by this tag
	const FName KochArenaBossStart(TEXT("Boss.Start"));
	const FName KochArenaBossDefeated(TEXT("Boss.Defeated"));
	constexpr float KochArenaCheckInterval = 0.5f; // s
}

AKochBossArena::AKochBossArena()
{
	PrimaryActorTick.bCanEverTick = false;
	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	Trigger->InitBoxExtent(FVector(800.0, 800.0, 600.0));
	Trigger->SetCollisionProfileName(TEXT("Trigger"));
	Trigger->SetCanEverAffectNavigation(false);
	RootComponent = Trigger;
	BossSpawn = CreateDefaultSubobject<USceneComponent>(TEXT("BossSpawn"));
	BossSpawn->SetupAttachment(Trigger);
	BossSpawn->SetRelativeLocation(FVector(600.0, 0.0, 0.0));

	IntroSpeaker = NSLOCTEXT("KochBoss", "IntroSpeaker", "Security Chief Dorn");
	IntroLine = NSLOCTEXT("KochBoss", "IntroLine", "You should have stayed fired. Nobody walks out of my yard.");
}

void AKochBossArena::BeginPlay()
{
	Super::BeginPlay();
	Trigger->OnComponentBeginOverlap.AddDynamic(this, &AKochBossArena::HandleOverlap);
	if (UKochCheckpointSubsystem* Checkpoints = UKochCheckpointSubsystem::Get(this))
	{
		RespawnHandle = Checkpoints->OnPlayerRespawned.AddUObject(this, &AKochBossArena::HandlePlayerRespawned);
	}
}

void AKochBossArena::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(CheckTimer);
	if (UKochCheckpointSubsystem* Checkpoints = UKochCheckpointSubsystem::Get(this))
	{
		Checkpoints->OnPlayerRespawned.Remove(RespawnHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void AKochBossArena::HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled() || bDefeated || Boss.IsValid() || !BossClass || CVarKochBoss.GetValueOnGameThread() == 0)
	{
		return;
	}
	StartBoss(*Pawn);
}

void AKochBossArena::StartBoss(APawn& Player)
{
	UWorld* World = GetWorld();
	const AKochBoss* Defaults = BossClass->GetDefaultObject<AKochBoss>();
	const float HalfHeight = Defaults->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();

	// The editor height is a hint: navmesh first, else the floor below the spawn point.
	FVector Feet = BossSpawn->GetComponentLocation();
	FNavLocation NavPoint;
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	FHitResult Floor;
	if (Nav && Nav->GetDefaultNavDataInstance() && Nav->ProjectPointToNavigation(Feet, NavPoint, FVector(300.0, 300.0, 800.0)))
	{
		Feet = NavPoint.Location;
	}
	else if (World->LineTraceSingleByChannel(Floor, Feet + FVector(0.0, 0.0, 600.0), Feet - FVector(0.0, 0.0, 1500.0), ECC_Visibility,
		FCollisionQueryParams(SCENE_QUERY_STAT(KochArenaFloor), false, &Player)))
	{
		Feet = Floor.ImpactPoint;
	}

	if (UKochPopulationSubsystem* Population = UKochPopulationSubsystem::Get(this))
	{
		Population->ClearGuardsNear(GetActorLocation(), ClearRadius); // a duel, not a crowd
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	const FRotator Facing(0.0, (Player.GetActorLocation() - Feet).Rotation().Yaw, 0.0);
	AKochBoss* NewBoss = World->SpawnActor<AKochBoss>(BossClass, Feet + FVector(0.0, 0.0, HalfHeight + 5.0), Facing, Params);
	if (!NewBoss)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("%s: could not spawn the boss."), *GetName());
		return;
	}
	if (!NewBoss->GetController())
	{
		NewBoss->SpawnDefaultController();
	}
	if (const AAIController* Brain = Cast<AAIController>(NewBoss->GetController()))
	{
		if (UBrainComponent* Logic = Brain->GetBrainComponent())
		{
			Logic->StopLogic(TEXT("BossIntro"));
		}
	}
	NewBoss->Tags.AddUnique(KochArenaBossTag);
	Boss = NewBoss;
	GetWorldTimerManager().SetTimer(CheckTimer, this, &AKochBossArena::CheckBoss, KochArenaCheckInterval, true);

	// his intro cutscene first (once per run); he stays dormant until it ends or is skipped
	UKochCinematicSubsystem* Cinematics = UKochCinematicSubsystem::Get(this);
	if (Cinematics && Cinematics->PlayForEvent(KochArenaBossIntro, FSimpleDelegate::CreateUObject(this, &AKochBossArena::BeginFight)))
	{
		return;
	}
	BeginFight();
}

void AKochBossArena::BeginFight()
{
	AKochBoss* Current = Boss.Get();
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!Current || !Current->IsAlive() || !Player)
	{
		return;
	}
	Current->StartFight(Player);
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		// the cutscene (if any) carried the intro line already
		if (!UKochCinematicSubsystem::Get(this) || !UKochCinematicSubsystem::Get(this)->WasPlayed(KochArenaBossIntro))
		{
			Narrative->ShowSubtitle(IntroSpeaker, IntroLine, 0.0f);
		}
		Narrative->NotifyStoryEvent(KochArenaBossStart);
	}
}

void AKochBossArena::CheckBoss()
{
	const AKochBoss* Current = Boss.Get();
	if (Current && Current->IsAlive())
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(CheckTimer);
	if (Current)
	{
		bDefeated = true;
		if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
		{
			Narrative->NotifyStoryEvent(KochArenaBossDefeated);
		}
	}
}

void AKochBossArena::HandlePlayerRespawned(APawn* NewPawn)
{
	if (!bDefeated && Boss.IsValid())
	{
		if (!Boss->IsAlive())
		{
			CheckBoss(); // he fell in the same moment as the player: that is still his defeat
			return;
		}
		RemoveBoss(); // re-armed: walking in again restarts the fight at full health
		if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
		{
			Narrative->NotifyStoryEvent(TEXT("Boss.Aborted"));
		}
	}
}

void AKochBossArena::RemoveBoss()
{
	GetWorldTimerManager().ClearTimer(CheckTimer);
	if (AKochBoss* Current = Boss.Get())
	{
		for (const TWeakObjectPtr<AKochK9>& Dog : Current->GetDogs())
		{
			if (AKochK9* Alive = Dog.Get())
			{
				Alive->Destroy();
			}
		}
		if (AController* Brain = Current->GetController())
		{
			Brain->Destroy();
		}
		Current->Destroy(); // EndPlay hides the HUD bar
	}
	Boss.Reset();
}
