// See KochPopulationSubsystem.h.

#include "AI/KochPopulationSubsystem.h"
#include "AI/KochZombieComponent.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "AI/KochGuardSpawner.h"
#include "AI/KochPatrolRoute.h"
#include "AI/KochEnemyCharacter.h"
#include "AI/KochAwarenessComponent.h"
#include "AI/KochSquadSubsystem.h"
#include "AI/KochGateEncounter.h"
#include "Weapons/KochInventoryComponent.h"
#include "ShooterCharacter.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "NavigationSystem.h"
#include "World/KochCheckpointSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "ShooterWeapon.h"
#include "AIController.h"
#include "CollisionQueryParams.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Perception/AIPerceptionSystem.h"
#include "Perception/AISense_Sight.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	constexpr float KochPopUpdateInterval = 0.25f;     // s
	constexpr int32 KochPopMaxActiveGuards = 10;       // combat AI near the player (frame budget)
	constexpr float KochPopPlayerNavRadius = 4000.0f;  // cm of navmesh tiles around the player
	constexpr float KochPopGuardNavRadius = 2500.0f;   // cm around each guard (patrol legs are short)
	constexpr float KochPopArriveRadius = 130.0f;      // cm; "at the patrol point"
	constexpr float KochPopCalmNoticeScale = 2.0f;     // calm patrols take twice as long to notice (fair for strangers)
	constexpr float KochPopCalloutRadius = 4500.0f;    // cm; squad radio reach, keeps fights local
	constexpr float KochPopAlarmResponseRadius = 4500.0f; // cm; calm guards this close come to an alarm
	constexpr double KochPopAlarmHoldTime = 8.0;       // s without contact before Alarm cools to Search
	constexpr double KochPopMinSearchTime = 6.0;       // s of Search before it may calm down
	constexpr double KochPopMaxSearchTime = 45.0;      // s; Search always ends after this
	constexpr double KochPopSuspiciousHoldTime = 4.0;  // s of quiet before Suspicious calms down
	constexpr double KochPopCorpseScanInterval = 1.0;  // s
	constexpr double KochPopCorpseCheckInterval = 0.5; // s
	constexpr float KochPopCorpseSightRange = 2000.0f; // cm
	constexpr float KochPopCorpseSightCos = 0.42f;     // cos(65 deg) half-angle
	constexpr float KochPopRushRange = 2500.0f;        // cm; guards this close push a reloading player
	constexpr float KochPopRushTime = 2.5f;            // s
	constexpr int32 KochPopMaxRushers = 2;
	constexpr double KochPopBarkInterval = 4.0;        // s between two barks
	constexpr float KochPopBarkRange = 3000.0f;        // cm; barks farther away are not heard
	constexpr double KochPopNoNavWarnDelay = 5.0;      // s after start before warning about a missing navmesh
	const FName KochPopCorpseTag(TEXT("KochCorpse"));
	constexpr double KochPopRespawnGrace = 3.0;        // s the respawned player is invisible and safe (until he fires)
	constexpr float KochPopRespawnClearRadius = 4000.0f; // cm; guards this close to the respawned player are removed
	constexpr float KochPopMinSpawnDistance = 2500.0f; // cm; never appear closer, and never in his sight
	constexpr float KochPopGunfireRange = 4000.0f;     // cm; every enemy this close hears the player's shots
	constexpr double KochPopGunfireInterval = 0.5;     // s between two gunfire broadcasts while he keeps firing
	constexpr float KochPopDirectSightRange = 1500.0f; // cm; clear sight this close always engages
	constexpr float KochPopDirectSightRelease = 2500.0f; // cm; beyond this the forced sight is dropped
	constexpr float KochPopDirectSightCos = 0.34f;     // cos(70 deg): his vision cone for the fallback check
	constexpr float KochPopFeelRange = 500.0f;         // cm; this close he notices you behind him too
	constexpr double KochPopFallRecoverTime = 3.0;     // s of falling before he is put back
	constexpr float KochPopFallDepth = 800.0f;         // cm below his spawn = fell through the world
	constexpr double KochPopStuckTime = 6.0;           // s without progress towards his anchor = stuck
	constexpr int32 KochPopMaxFailedSpawns = 20;       // updates without ground before spawning at the raw hint
	const FVector KochPopNavProjectExtent(300.0, 300.0, 800.0); // cm; the editor height is only a hint
	const FVector KochPopNavStoreyExtent(300.0, 300.0, 160.0);  // cm; but a post in a gallery is not on the roof over it
	constexpr double KochPopMaxAbovePost = 160.0;      // cm; a surface higher than this over the post is a roof (its floor is still loading)

	TAutoConsoleVariable<int32> CVarKochAIDebug(
		TEXT("koch.AIDebug"), 0,
		TEXT("1: logs every enemy's awareness state, distance and sight every 2 s (LogKochSimulator)."),
		ECVF_Default);

	enum class EKochPopBark : uint8 { Suspicious, Spotted, Search, GiveUp, Body, Reload, FallBack };

	// Player-facing barks: placeholders until the lore author writes them (String Table later).
	FText KochPopBarkText(EKochPopBark Bark)
	{
		switch (Bark)
		{
		case EKochPopBark::Suspicious: return NSLOCTEXT("KochPopulation", "BarkSuspicious", "Heard something. Checking it out.");
		case EKochPopBark::Spotted:    return NSLOCTEXT("KochPopulation", "BarkSpotted", "Contact! Intruder on site!");
		case EKochPopBark::Search:     return NSLOCTEXT("KochPopulation", "BarkSearch", "Lost him. Spread out, sweep the area.");
		case EKochPopBark::GiveUp:     return NSLOCTEXT("KochPopulation", "BarkGiveUp", "Nothing here. Back to posts.");
		case EKochPopBark::Body:       return NSLOCTEXT("KochPopulation", "BarkBody", "Man down! We've got a body here!");
		case EKochPopBark::FallBack:   return NSLOCTEXT("KochPopulation", "BarkFallBack", "I'm hit! Falling back, cover me!");
		default:                       return NSLOCTEXT("KochPopulation", "BarkReload", "He's reloading! Push, push!");
		}
	}

	bool KochPopIsCorpse(const ACharacter& Character)
	{
		if (Character.ActorHasTag(KochPopCorpseTag))
		{
			return true;
		}
		const AKochEnemyCharacter* Enemy = Cast<AKochEnemyCharacter>(&Character);
		return Enemy && !Enemy->IsAlive();
	}
}

UKochPopulationSubsystem* UKochPopulationSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UKochPopulationSubsystem>() : nullptr;
}

bool UKochPopulationSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochPopulationSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (UKochAlertSubsystem* Alert = InWorld.GetSubsystem<UKochAlertSubsystem>())
	{
		Alert->OnAlertChanged.AddUniqueDynamic(this, &UKochPopulationSubsystem::HandleAlertChanged);
	}
	if (UKochCheckpointSubsystem* Checkpoints = InWorld.GetSubsystem<UKochCheckpointSubsystem>())
	{
		RespawnHandle = Checkpoints->OnPlayerRespawned.AddUObject(this, &UKochPopulationSubsystem::HandlePlayerRespawned);
	}
}

void UKochPopulationSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(UpdateTimer);
		if (UKochCheckpointSubsystem* Checkpoints = World->GetSubsystem<UKochCheckpointSubsystem>())
		{
			Checkpoints->OnPlayerRespawned.Remove(RespawnHandle);
		}
	}
	Super::Deinitialize();
}

void UKochPopulationSubsystem::RegisterSpawner(AKochGuardSpawner* Spawner)
{
	UWorld* World = GetWorld();
	if (!Spawner || !World)
	{
		return;
	}
	Spawners.AddUnique(Spawner);
	if (!World->GetTimerManager().IsTimerActive(UpdateTimer))
	{
		World->GetTimerManager().SetTimer(UpdateTimer, this, &UKochPopulationSubsystem::Update, KochPopUpdateInterval, true);
		if (UKochSquadSubsystem* Squad = World->GetSubsystem<UKochSquadSubsystem>())
		{
			Squad->CalloutRadius = KochPopCalloutRadius;
		}
	}
}

void UKochPopulationSubsystem::UnregisterSpawner(AKochGuardSpawner* Spawner, bool bDespawnGuard)
{
	if (Spawner)
	{
		if (bDespawnGuard)
		{
			DespawnGuard(*Spawner);
		}
		Spawners.Remove(Spawner);
	}
}

int32 UKochPopulationSubsystem::GetActiveGuardCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
	{
		const AKochGuardSpawner* Spawner = Weak.Get();
		const AKochEnemyCharacter* Guard = Spawner ? Spawner->Guard.Get() : nullptr;
		Count += (Guard && Guard->IsAlive()) ? 1 : 0;
	}
	return Count;
}

////////////////////////////////////////////////////////////////////
// Update

void UKochPopulationSubsystem::Update()
{
	UWorld* World = GetWorld();
	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!World || !Player)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();

	KochNavigation::AddInvoker(*Player, KochPopPlayerNavRadius); // a respawned player is a new pawn
	KochNavigation::EnsureRuntimeNavMesh(*World, Player->GetActorLocation(), NavState);
	if (!bWarnedNoNavMesh && Now > KochPopNoNavWarnDelay && !KochNavigation::HasNavMesh(*World))
	{
		bWarnedNoNavMesh = true;
		UE_LOG(LogKochSimulator, Warning, TEXT("Population: no navmesh in this world, guards cannot walk. Enable invoker navigation "
			"(NavigationSystemV1 bGenerateNavigationOnlyAroundNavigationInvokers=True, RecastNavMesh RuntimeGeneration=Dynamic)."));
	}

	UpdateSpawning(*Player);
	for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
	{
		AKochGuardSpawner* Spawner = Weak.Get();
		AKochEnemyCharacter* Guard = Spawner ? Spawner->Guard.Get() : nullptr;
		if (Guard && Guard->IsAlive())
		{
			UpdateGuardSafety(*Spawner, *Guard, Now);
			UpdatePatrol(*Spawner, *Guard, Now);
		}
	}
	UpdateGunfire(*Player);
	UpdateDirectSight(*Player);
	UpdateSiteAlert(Now);
	if (CVarKochAIDebug.GetValueOnGameThread() != 0 && Now >= NextDebugTime)
	{
		NextDebugTime = Now + 2.0;
		DumpDebug(*Player);
	}

	if (Now >= NextCorpseScanTime)
	{
		NextCorpseScanTime = Now + KochPopCorpseScanInterval;
		CollectCorpses();
	}
	if (Now >= NextCorpseCheckTime)
	{
		NextCorpseCheckTime = Now + KochPopCorpseCheckInterval;
		CheckCorpses();
	}
	UpdateReloadRush(*Player);
}

void UKochPopulationSubsystem::UpdateSpawning(APawn& Player)
{
	const FVector PlayerLocation = Player.GetActorLocation();
	const UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this);
	const bool bCalmSite = !Alert || Alert->GetAlertLevel() == EKochAlertLevel::Calm;

	int32 Active = 0;
	TArray<AKochGuardSpawner*, TInlineAllocator<16>> Candidates;
	for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
	{
		AKochGuardSpawner* Spawner = Weak.Get();
		if (!Spawner || !Spawner->GuardClass)
		{
			continue;
		}
		const float Distance = FVector::Dist(Spawner->GetActorLocation(), PlayerLocation);
		AKochEnemyCharacter* Guard = Spawner->Guard.Get();
		if (Guard)
		{
			if (!Guard->IsAlive())
			{
				Spawner->bKilled = true; // stays down until the player respawns
				continue;
			}
			// Far, calm and unseen: remove him; he comes back when the player returns.
			const float GuardDistance = FVector::Dist(Guard->GetActorLocation(), PlayerLocation);
			if (bCalmSite && GuardDistance > Spawner->DespawnRadius && Guard->GetAwareness()->GetState() == EKochAwareness::Unaware
				&& !Guard->WasRecentlyRendered(1.0f))
			{
				DespawnGuard(*Spawner);
				continue;
			}
			++Active;
		}
		else if (!Spawner->bKilled && Distance < Spawner->ActivationRadius && (!Spawner->bAfterGate || IsGateWon()) && CanSpawnUnseen(*Spawner, Player))
		{
			Candidates.Add(Spawner);
		}
	}

	if (bSpawningHeld || UKochCinematicSubsystem::IsCinematicPlaying(this))
	{
		return;
	}
	// Nearest first, within the active budget.
	Candidates.Sort([&PlayerLocation](const AKochGuardSpawner& A, const AKochGuardSpawner& B)
	{
		return FVector::DistSquared(A.GetActorLocation(), PlayerLocation) < FVector::DistSquared(B.GetActorLocation(), PlayerLocation);
	});
	for (AKochGuardSpawner* Spawner : Candidates)
	{
		if (Active >= KochPopMaxActiveGuards)
		{
			break;
		}
		SpawnGuard(*Spawner, Player);
		Active += Spawner->Guard.IsValid() ? 1 : 0;
	}
}

void UKochPopulationSubsystem::SpawnGuard(AKochGuardSpawner& Spawner, APawn& Player)
{
	UWorld* World = GetWorld();
	const AKochEnemyCharacter* Defaults = Spawner.GuardClass->GetDefaultObject<AKochEnemyCharacter>();
	const float HalfHeight = Defaults->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	FVector Feet = Spawner.GetActorLocation() - FVector(0.0, 0.0, HalfHeight);
	if (Spawner.bProjectToGround && !ResolveSpawnPoint(Spawner.GetActorLocation(), HalfHeight, Feet))
	{
		if (++Spawner.FailedSpawns < KochPopMaxFailedSpawns)
		{
			return; // cells or navmesh not there yet: try again on a later update
		}
		UE_LOG(LogKochSimulator, Warning, TEXT("Population: no ground found for %s; spawning at its editor spot."), *Spawner.GetName());
	}
	Spawner.FailedSpawns = 0;
	Spawner.Home = Feet;
	Spawner.PostYaw = PickOpenYaw(Feet, Spawner.GetActorRotation().Yaw);

	const FTransform SpawnTransform(FRotator(0.0, Spawner.PostYaw, 0.0), Feet + FVector(0.0, 0.0, HalfHeight + 5.0));
	AKochEnemyCharacter* Guard = World->SpawnActorDeferred<AKochEnemyCharacter>(Spawner.GuardClass, SpawnTransform, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!Guard)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Population: could not spawn %s at %s"), *GetNameSafe(Spawner.GuardClass), *Spawner.GetName());
		return;
	}
	Guard->SetBodyScaleMultiplier(FMath::FRandRange(Spawner.BodyScaleRange.X, Spawner.BodyScaleRange.Y));
	Guard->FinishSpawning(SpawnTransform);
	if (!Guard->GetController())
	{
		Guard->SpawnDefaultController();
	}
	Guard->SetCalmWalkSpeed(Spawner.CalmWalkSpeed);
	Guard->ApplyCrowdOptimizations();
	UKochAwarenessComponent* Awareness = Guard->GetAwareness();
	Awareness->CalmNoticeScale = KochPopCalmNoticeScale;
	Awareness->bGlimpseMakesSuspicious = true;
	Awareness->OnStateChanged.AddUObject(this, &UKochPopulationSubsystem::HandleGuardStateChanged);
	KochNavigation::AddInvoker(*Guard, KochPopGuardNavRadius);
	// The sight sense starts with the first enemy; a player pawn that existed before is not picked up by itself.
	UAIPerceptionSystem::RegisterPerceptionStimuliSource(this, UAISense_Sight::StaticClass(), &Player);

	Spawner.Guard = Guard;
	Spawner.RouteIndex = 0;
	Spawner.RouteDirection = 1;
	Spawner.WaitUntil = 0.0;
	Spawner.LastGoodLocation = Guard->GetActorLocation();
	Spawner.FallingSince = -1.0;
	Spawner.ProgressLocation = Guard->GetActorLocation();
	Spawner.ProgressTime = World->GetTimeSeconds();
	if (const AKochPatrolRoute* Route = Spawner.Route; Route && Route->Num() > 0)
	{
		Guard->SetAnchorLocation(Route->GetWorldPoint(0));
	}
	UE_LOG(LogKochSimulator, Log, TEXT("Population: %s spawned %s at %s"), *Spawner.GetName(), *Guard->GetName(), *Feet.ToCompactString());
}

bool UKochPopulationSubsystem::ResolveSpawnPoint(const FVector& Hint, float HalfHeight, FVector& OutFeet) const
{
	UWorld* World = GetWorld();
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	FNavLocation NavPoint;
	const bool bHasNav = Nav && Nav->GetDefaultNavDataInstance();
	if (bHasNav && Nav->ProjectPointToNavigation(Hint, NavPoint, KochPopNavStoreyExtent))
	{
		OutFeet = NavPoint.Location;
		return true;
	}

	// No navmesh here yet: walkable ground with room for the capsule, the hit nearest the hint height (terraces,
	// canopies and roofs stack several surfaces). Centre first, then two rings.
	const FCollisionShape Capsule = FCollisionShape::MakeCapsule(34.0f, HalfHeight - 5.0f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochPopSpawnGround), false);
	for (int32 Ring = 0; Ring < 3; ++Ring)
	{
		const int32 Count = Ring == 0 ? 1 : 8;
		for (int32 i = 0; i < Count; ++i)
		{
			const float Angle = 2.0f * PI * i / Count;
			const FVector Column = Hint + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0) * (Ring * 350.0f);
			FVector Start = Column + FVector(0.0, 0.0, 700.0);
			const FVector End = Column - FVector(0.0, 0.0, 1500.0);
			float BestError = TNumericLimits<float>::Max();
			bool bFound = false;
			for (int32 Layer = 0; Layer < 4; ++Layer)
			{
				FHitResult Hit;
				if (!World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
				{
					break;
				}
				const FVector Candidate = Hit.ImpactPoint;
				if (Hit.ImpactNormal.Z > 0.7f && Candidate.Z < Hint.Z + KochPopMaxAbovePost && FMath::Abs(Candidate.Z - Hint.Z) < BestError
					&& !World->OverlapBlockingTestByChannel(Candidate + FVector(0.0, 0.0, HalfHeight + 5.0), FQuat::Identity, ECC_Pawn, Capsule))
				{
					BestError = FMath::Abs(Candidate.Z - Hint.Z);
					OutFeet = Candidate;
					bFound = true;
				}
				Start = Candidate - FVector(0.0, 0.0, 5.0); // continue below this surface
			}
			if (bFound)
			{
				return true;
			}
		}
	}
	if (bHasNav && Nav->ProjectPointToNavigation(Hint, NavPoint, KochPopNavProjectExtent) && NavPoint.Location.Z < Hint.Z + KochPopMaxAbovePost)
	{
		OutFeet = NavPoint.Location;
		return true;
	}
	return false;
}

float UKochPopulationSubsystem::PickOpenYaw(const FVector& Feet, float Preferred) const
{
	UWorld* World = GetWorld();
	const FVector Eye = Feet + FVector(0.0, 0.0, 160.0);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochPopPostYaw), false);
	constexpr float Probe = 800.0f; // cm
	float BestYaw = Preferred;
	float BestFree = -1.0f;
	for (int32 i = 0; i < 8; ++i)
	{
		const float Yaw = Preferred + 45.0f * i;
		const FVector End = Eye + FRotator(0.0, Yaw, 0.0).Vector() * Probe;
		FHitResult Hit;
		const float Free = World->LineTraceSingleByChannel(Hit, Eye, End, ECC_Visibility, Params) ? Hit.Distance : Probe;
		if (i == 0 && Free >= 400.0f)
		{
			return Preferred; // the authored facing is fine
		}
		if (Free > BestFree)
		{
			BestFree = Free;
			BestYaw = Yaw;
		}
	}
	return BestYaw;
}

void UKochPopulationSubsystem::PickPatrolPoint(AKochGuardSpawner& Spawner, AKochEnemyCharacter& Guard) const
{
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	FNavLocation Point;
	// Around home first; the guard's own tiles (KochPopGuardNavRadius) are built even when home's are not.
	if (Nav && (Nav->GetRandomReachablePointInRadius(Spawner.Home, Spawner.PatrolRadius, Point)
		|| Nav->GetRandomReachablePointInRadius(Guard.GetActorLocation(), FMath::Min(Spawner.PatrolRadius, KochPopGuardNavRadius * 0.8f), Point)))
	{
		Guard.SetAnchorLocation(Point.Location);
	}
}

void UKochPopulationSubsystem::UpdateGuardSafety(AKochGuardSpawner& Spawner, AKochEnemyCharacter& Guard, double Now)
{
	const UCharacterMovementComponent* Move = Guard.GetCharacterMovement();
	if (!Move)
	{
		return;
	}
	// Fell through the floor or off the map: put him back where he last stood.
	if (Move->IsMovingOnGround())
	{
		Spawner.LastGoodLocation = Guard.GetActorLocation();
		Spawner.FallingSince = -1.0;
	}
	else if (Move->IsFalling() && Spawner.FallingSince < 0.0)
	{
		Spawner.FallingSince = Now;
	}
	if ((Spawner.FallingSince >= 0.0 && Now - Spawner.FallingSince > KochPopFallRecoverTime)
		|| Guard.GetActorLocation().Z < Spawner.Home.Z - KochPopFallDepth)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Population: %s fell; putting him back at %s"), *Guard.GetName(), *Spawner.LastGoodLocation.ToCompactString());
		Guard.TeleportTo(Spawner.LastGoodLocation, Guard.GetActorRotation());
		Guard.GetCharacterMovement()->StopMovementImmediately();
		Spawner.FallingSince = -1.0;
	}

	// Stuck while calmly walking to his anchor: give him another one.
	if (Guard.GetAwareness()->GetState() != EKochAwareness::Unaware
		|| FVector::Dist2D(Guard.GetActorLocation(), Guard.GetAnchorLocation()) < KochPopArriveRadius
		|| FVector::Dist2D(Guard.GetActorLocation(), Spawner.ProgressLocation) > 100.0f)
	{
		Spawner.ProgressLocation = Guard.GetActorLocation();
		Spawner.ProgressTime = Now;
	}
	else if (Now - Spawner.ProgressTime > KochPopStuckTime)
	{
		Spawner.ProgressTime = Now;
		if (Spawner.PatrolRadius > 0.0f && !Spawner.Route)
		{
			PickPatrolPoint(Spawner, Guard);
		}
		else if (!Spawner.Route)
		{
			Guard.SetAnchorLocation(Guard.GetActorLocation()); // posted: the post is where he stands now
		}
		else
		{
			Spawner.RouteIndex = Spawner.Route->NextIndex(Spawner.RouteIndex, Spawner.RouteDirection);
			Guard.SetAnchorLocation(Spawner.Route->GetWorldPoint(Spawner.RouteIndex));
		}
	}
}

void UKochPopulationSubsystem::DespawnGuard(AKochGuardSpawner& Spawner)
{
	if (AKochEnemyCharacter* Guard = Spawner.Guard.Get())
	{
		Guard->GetAwareness()->OnStateChanged.RemoveAll(this);
		if (AController* Controller = Guard->GetController())
		{
			Controller->Destroy(); // the AI controller would outlive the pawn otherwise
		}
		Guard->Destroy();
	}
	Spawner.Guard.Reset();
}

void UKochPopulationSubsystem::UpdatePatrol(AKochGuardSpawner& Spawner, AKochEnemyCharacter& Guard, double Now)
{
	if (Guard.GetAwareness()->GetState() != EKochAwareness::Unaware)
	{
		return;
	}
	const AKochPatrolRoute* Route = Spawner.Route;
	if ((!Route || Route->Num() == 0) && Spawner.PatrolRadius > 0.0f)
	{
		// Area patrol: random reachable points around home, a pause at each.
		if (FVector::Dist2D(Guard.GetActorLocation(), Guard.GetAnchorLocation()) > KochPopArriveRadius)
		{
			return;
		}
		if (Spawner.WaitUntil <= 0.0)
		{
			Spawner.WaitUntil = Now + FMath::FRandRange(2.0, 5.0);
		}
		else if (Now >= Spawner.WaitUntil)
		{
			Spawner.WaitUntil = 0.0;
			PickPatrolPoint(Spawner, Guard);
		}
		return;
	}
	if (!Route || Route->Num() == 0)
	{
		// Posted: once back at the post, face the open way picked at spawn (lowest focus priority; fighting tasks override it).
		AAIController* Controller = Cast<AAIController>(Guard.GetController());
		if (Controller && FVector::Dist2D(Guard.GetActorLocation(), Guard.GetAnchorLocation()) < KochPopArriveRadius)
		{
			Controller->SetFocalPoint(Guard.GetActorLocation() + FRotator(0.0, Spawner.PostYaw, 0.0).Vector() * 1000.0, EAIFocusPriority::Default);
		}
		return;
	}

	const FVector Point = Route->GetWorldPoint(Spawner.RouteIndex);
	if (FVector::Dist2D(Guard.GetActorLocation(), Point) > KochPopArriveRadius)
	{
		Guard.SetAnchorLocation(Point); // also brings him back to the route after a search
		return;
	}
	if (Spawner.WaitUntil <= 0.0)
	{
		Spawner.WaitUntil = Now + Route->PickWaitTime();
		return;
	}
	if (Now >= Spawner.WaitUntil)
	{
		Spawner.RouteIndex = Route->NextIndex(Spawner.RouteIndex, Spawner.RouteDirection);
		Spawner.WaitUntil = 0.0;
		Guard.SetAnchorLocation(Route->GetWorldPoint(Spawner.RouteIndex));
	}
}

////////////////////////////////////////////////////////////////////
// Site alert

void UKochPopulationSubsystem::UpdateSiteAlert(double Now)
{
	UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this);
	if (!Alert)
	{
		return;
	}
	bool bContact = false;
	bool bSearching = false;
	bool bSuspicious = false;
	FVector ContactLocation = FVector::ZeroVector;
	for (TActorIterator<AKochEnemyCharacter> It(GetWorld()); It; ++It)
	{
		const UKochAwarenessComponent* Awareness = It->IsAlive() ? It->GetAwareness() : nullptr;
		if (!Awareness)
		{
			continue;
		}
		switch (Awareness->GetState())
		{
		case EKochAwareness::Engage:
		case EKochAwareness::Hunt:
			bContact = true;
			ContactLocation = Awareness->GetLastKnownLocation();
			break;
		case EKochAwareness::Search:
			bSearching = true;
			break;
		case EKochAwareness::Suspicious:
			bSuspicious = true;
			break;
		default:
			break;
		}
	}

	const double Quiet = Now - Alert->GetLastActivityTime();
	const double InLevel = Now - Alert->GetLevelStartTime();
	switch (Alert->GetAlertLevel())
	{
	case EKochAlertLevel::Alarm:
		if (bContact)
		{
			Alert->ReportContact(ContactLocation);
		}
		else if (Quiet > KochPopAlarmHoldTime)
		{
			Alert->SetAlertLevel(EKochAlertLevel::Search);
		}
		break;
	case EKochAlertLevel::Search:
		if (bContact)
		{
			Alert->RaiseAlert(EKochAlertLevel::Alarm, ContactLocation, nullptr);
		}
		else if ((!bSearching && InLevel > KochPopMinSearchTime) || InLevel > KochPopMaxSearchTime)
		{
			Alert->SetAlertLevel(EKochAlertLevel::Calm);
		}
		break;
	case EKochAlertLevel::Suspicious:
		if (!bSuspicious && !bSearching && !bContact && Quiet > KochPopSuspiciousHoldTime)
		{
			Alert->SetAlertLevel(EKochAlertLevel::Calm);
		}
		break;
	default:
		break;
	}
}

void UKochPopulationSubsystem::HandleAlertChanged(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel)
{
	const UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this);
	if (Alert && (NewLevel == EKochAlertLevel::Alarm || NewLevel == EKochAlertLevel::Search))
	{
		// Calm guards nearby come over and sweep the spot; whoever actually saw the player already hunts him.
		SendSearchOrders(Alert->GetLastAlertLocation(), KochPopAlarmResponseRadius);
	}
}

void UKochPopulationSubsystem::SendSearchOrders(const FVector& Location, float Radius)
{
	const float RadiusSq = FMath::Square(Radius);
	for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
	{
		const AKochGuardSpawner* Spawner = Weak.Get();
		AKochEnemyCharacter* Guard = Spawner ? Spawner->Guard.Get() : nullptr;
		if (Guard && Guard->IsAlive() && FVector::DistSquared(Guard->GetActorLocation(), Location) <= RadiusSq)
		{
			Guard->GetAwareness()->ReceiveSearchOrder(Location);
		}
	}
}

////////////////////////////////////////////////////////////////////
// Bodies

void UKochPopulationSubsystem::CollectCorpses()
{
	Corpses.RemoveAll([](const FKochCorpseRecord& Record) { return !Record.Actor.IsValid(); });
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		ACharacter* Character = *It;
		if (!KochPopIsCorpse(*Character))
		{
			continue;
		}
		const bool bKnown = Corpses.ContainsByPredicate([Character](const FKochCorpseRecord& Record) { return Record.Actor.Get() == Character; });
		if (!bKnown)
		{
			Corpses.Add({ Character, false });
		}
	}
}

void UKochPopulationSubsystem::CheckCorpses()
{
	UWorld* World = GetWorld();
	UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this);
	for (FKochCorpseRecord& Record : Corpses)
	{
		const ACharacter* Corpse = Cast<ACharacter>(Record.Actor.Get());
		if (Record.bDiscovered || !Corpse)
		{
			continue;
		}
		// The ragdoll slides away from the capsule: look at the body itself.
		const FVector BodyLocation = (Corpse->GetMesh() ? Corpse->GetMesh()->GetComponentLocation() : Corpse->GetActorLocation()) + FVector(0.0, 0.0, 20.0);
		for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
		{
			const AKochGuardSpawner* Spawner = Weak.Get();
			AKochEnemyCharacter* Guard = Spawner ? Spawner->Guard.Get() : nullptr;
			UKochAwarenessComponent* Awareness = Guard ? Guard->GetAwareness() : nullptr;
			if (!Awareness || !Guard->IsAlive() || Guard->IsBlinded() || Awareness->IsPassive() || Awareness->GetState() == EKochAwareness::Engage)
			{
				continue;
			}
			const FVector Eye = Guard->GetPawnViewLocation();
			const FVector ToBody = BodyLocation - Eye;
			const float Distance = ToBody.Size();
			if (Distance > KochPopCorpseSightRange || FVector::DotProduct(ToBody / FMath::Max(Distance, 1.0f), Guard->GetActorForwardVector()) < KochPopCorpseSightCos)
			{
				continue;
			}
			FCollisionQueryParams Params(SCENE_QUERY_STAT(KochCorpseSight), false, Guard);
			Params.AddIgnoredActor(Corpse);
			if (World->LineTraceTestByChannel(Eye, BodyLocation, ECC_Visibility, Params))
			{
				continue;
			}
			Record.bDiscovered = true;
			Bark(static_cast<uint8>(EKochPopBark::Body), *Guard);
			Awareness->ReceiveSearchOrder(BodyLocation);
			if (Alert)
			{
				Alert->RaiseAlert(EKochAlertLevel::Alarm, BodyLocation, Guard);
			}
			break;
		}
	}
}

////////////////////////////////////////////////////////////////////
// Reload rush, barks, reset

void UKochPopulationSubsystem::UpdateReloadRush(const APawn& Player)
{
	bool bReloading = false;
	Player.ForEachAttachedActors([&bReloading](AActor* Attached)
	{
		const AShooterWeapon* Weapon = Cast<AShooterWeapon>(Attached);
		bReloading = Weapon && Weapon->IsReloading();
		return !bReloading; // stop at the first reloading weapon
	});
	if (bReloading && !bPlayerWasReloading)
	{
		const FVector PlayerLocation = Player.GetActorLocation();
		int32 Rushers = 0;
		const AKochEnemyCharacter* FirstRusher = nullptr;
		for (TActorIterator<AKochEnemyCharacter> It(GetWorld()); It && Rushers < KochPopMaxRushers; ++It)
		{
			UKochAwarenessComponent* Awareness = It->IsAlive() ? It->GetAwareness() : nullptr;
			if (Awareness && Awareness->GetState() == EKochAwareness::Engage && FVector::Dist(It->GetActorLocation(), PlayerLocation) < KochPopRushRange)
			{
				Awareness->RequestRush(KochPopRushTime);
				FirstRusher = FirstRusher ? FirstRusher : *It;
				++Rushers;
			}
		}
		if (FirstRusher)
		{
			Bark(static_cast<uint8>(EKochPopBark::Reload), *FirstRusher);
		}
	}
	bPlayerWasReloading = bReloading;
}

void UKochPopulationSubsystem::HandleGuardStateChanged(UKochAwarenessComponent* Source, EKochAwareness OldState, EKochAwareness NewState)
{
	const AActor* Guard = Source ? Source->GetOwner() : nullptr;
	if (!Guard)
	{
		return;
	}
	if (OldState == EKochAwareness::Unaware)
	{
		// The post's facing must not steer him while he moves with a purpose.
		const APawn* GuardPawn = Cast<APawn>(Guard);
		if (AAIController* Controller = GuardPawn ? Cast<AAIController>(GuardPawn->GetController()) : nullptr)
		{
			Controller->ClearFocus(EAIFocusPriority::Default);
		}
	}
	switch (NewState)
	{
	case EKochAwareness::Suspicious:
		Bark(static_cast<uint8>(EKochPopBark::Suspicious), *Guard);
		break;
	case EKochAwareness::Engage:
		if (OldState != EKochAwareness::Hunt) // a re-acquire mid-fight needs no new shout
		{
			Bark(static_cast<uint8>(EKochPopBark::Spotted), *Guard);
		}
		break;
	case EKochAwareness::Search:
		if (OldState == EKochAwareness::Hunt)
		{
			Bark(static_cast<uint8>(EKochPopBark::Search), *Guard);
		}
		break;
	case EKochAwareness::Unaware:
		if (OldState == EKochAwareness::Search)
		{
			Bark(static_cast<uint8>(EKochPopBark::GiveUp), *Guard);
		}
		break;
	default:
		break;
	}
}

void UKochPopulationSubsystem::Bark(uint8 Line, const AActor& Speaker)
{
	if (UKochZombieComponent::IsEnabled())
	{
		return; // zombies groan, they do not call out
	}
	const UWorld* World = GetWorld();
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (!Player || Now - LastBarkTime < KochPopBarkInterval || FVector::Dist(Player->GetActorLocation(), Speaker.GetActorLocation()) > KochPopBarkRange)
	{
		return;
	}
	// the same line at most once per 25 s: a repeated shout reads as a loop, not a squad
	static TMap<uint8, double> KochLastBarkByLine;
	if (const double* Last = KochLastBarkByLine.Find(Line); Last && Now - *Last < 25.0 && Now >= *Last)
	{
		return;
	}
	KochLastBarkByLine.Add(Line, Now);
	LastBarkTime = Now;
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->ShowSubtitle(NSLOCTEXT("KochPopulation", "BarkSpeaker", "Guard"), KochPopBarkText(static_cast<EKochPopBark>(Line)), 2.5f);
	}
}

bool UKochPopulationSubsystem::IsGateWon() const
{
	if (!bGateSearched)
	{
		bGateSearched = true;
		TActorIterator<AKochGateEncounter> It(GetWorld());
		GateEncounter = It ? *It : nullptr;
	}
	const AKochGateEncounter* Gate = GateEncounter.Get();
	return !Gate || Gate->GetEncounterState() == EKochGateState::Won;
}

void UKochPopulationSubsystem::UpdateGunfire(APawn& Player)
{
	const AShooterCharacter* Shooter = Cast<AShooterCharacter>(&Player);
	const UKochInventoryComponent* Inventory = Shooter ? Shooter->GetInventory() : nullptr;
	const AShooterWeapon* Weapon = Inventory ? Inventory->GetHeldWeapon() : nullptr;
	const double Now = GetWorld()->GetTimeSeconds();
	if (!Weapon || !Weapon->IsFiring() || Now - LastGunfireTime < KochPopGunfireInterval)
	{
		return;
	}
	LastGunfireTime = Now;
	GraceUntil = 0.0; // shooting ends the respawn grace
	const FVector ShotLocation = Player.GetActorLocation();
	for (TActorIterator<AKochEnemyCharacter> It(GetWorld()); It; ++It)
	{
		if (It->IsAlive() && FVector::DistSquared(It->GetActorLocation(), ShotLocation) < FMath::Square(KochPopGunfireRange))
		{
			It->GetAwareness()->HearGunfire(&Player, ShotLocation);
		}
	}
}

void UKochPopulationSubsystem::UpdateDirectSight(APawn& Player)
{
	UWorld* World = GetWorld();
	const FVector PlayerEye = Player.GetPawnViewLocation();
	const bool bPlayerAlive = !Player.ActorHasTag(FName("Dead")) && !IsPlayerShielded(this);
	for (TActorIterator<AKochEnemyCharacter> It(World); It; ++It)
	{
		AKochEnemyCharacter* Enemy = *It;
		UKochAwarenessComponent* Awareness = Enemy->IsAlive() ? Enemy->GetAwareness() : nullptr;
		if (!Awareness || Awareness->IsPassive() || !Player.ActorHasTag(Awareness->TargetTag))
		{
			continue; // the gate guard's beat and unarmed staff decide on their own
		}
		const FVector Eye = Enemy->GetPawnViewLocation();
		const FVector ToPlayer = PlayerEye - Eye;
		const float Distance = ToPlayer.Size();
		if (Distance > KochPopDirectSightRelease)
		{
			continue;
		}
		bool bVisible = false;
		if (bPlayerAlive && Distance < KochPopDirectSightRange
			&& (Distance < KochPopFeelRange || FVector::DotProduct(ToPlayer / FMath::Max(Distance, 1.0f), Enemy->GetActorForwardVector()) > KochPopDirectSightCos))
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(KochPopDirectSight), false, Enemy);
			Params.AddIgnoredActor(&Player);
			bVisible = !World->LineTraceTestByChannel(Eye, PlayerEye, ECC_Visibility, Params);
		}
		Awareness->ReportDirectSight(&Player, bVisible, KochPopUpdateInterval);
	}
}

void UKochPopulationSubsystem::DumpDebug(const APawn& Player) const
{
	for (TActorIterator<AKochEnemyCharacter> It(GetWorld()); It; ++It)
	{
		const UKochAwarenessComponent* Awareness = It->GetAwareness();
		UE_LOG(LogKochSimulator, Display, TEXT("AIDebug %s (%s): %s, %.0f m, sight %d, passive %d, blinded %d, alive %d, controller %s"),
			*It->GetName(), *GetNameSafe(It->GetClass()), *UEnum::GetValueAsString(Awareness->GetState()),
			FVector::Dist(It->GetActorLocation(), Player.GetActorLocation()) / 100.0f, Awareness->HasLineOfSight(), Awareness->IsPassive(),
			It->IsBlinded(), It->IsAlive(), *GetNameSafe(It->GetController()));
	}
}

void UKochPopulationSubsystem::HandlePlayerRespawned(APawn* NewPawn)
{
	if (NewPawn)
	{
		SettleAfterRespawn(*NewPawn);
	}
}

void UKochPopulationSubsystem::SettleAfterRespawn(const APawn& NewPawn)
{
	// Playtest 2026-12-09: guards waiting at the checkpoint killed the respawned player nine times in a row.
	UWorld* World = GetWorld();
	GraceUntil = World->GetTimeSeconds() + KochPopRespawnGrace;
	const FVector Spot = NewPawn.GetActorLocation();
	for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
	{
		AKochGuardSpawner* Spawner = Weak.Get();
		AKochEnemyCharacter* Guard = Spawner ? Spawner->Guard.Get() : nullptr;
		if (Guard && Guard->IsAlive() && FVector::Dist(Guard->GetActorLocation(), Spot) < KochPopRespawnClearRadius)
		{
			DespawnGuard(*Spawner); // comes back later, out of sight (CanSpawnUnseen)
		}
	}
	for (TActorIterator<AKochEnemyCharacter> It(World); It; ++It)
	{
		UKochAwarenessComponent* Awareness = It->IsAlive() ? It->GetAwareness() : nullptr;
		if (Awareness && !Awareness->IsPassive())
		{
			Awareness->ResetToCalm();
		}
	}
	bPlayerWasReloading = false;
	if (UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this))
	{
		Alert->SetAlertLevel(EKochAlertLevel::Calm);
	}
	UE_LOG(LogKochSimulator, Log, TEXT("Population: player respawned at %s; guards nearby cleared, %.0f s grace."), *Spot.ToCompactString(), KochPopRespawnGrace);
}

bool UKochPopulationSubsystem::CanSpawnUnseen(const AKochGuardSpawner& Spawner, const APawn& Player) const
{
	const FVector SpawnPoint = Spawner.GetActorLocation();
	if (FVector::Dist(SpawnPoint, Player.GetActorLocation()) < KochPopMinSpawnDistance)
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochPopSpawnSight), false, &Player);
	return GetWorld()->LineTraceTestByChannel(Player.GetPawnViewLocation(), SpawnPoint + FVector(0.0, 0.0, 60.0), ECC_Visibility, Params);
}

bool UKochPopulationSubsystem::IsPlayerShielded(const UObject* WorldContextObject)
{
	const UKochPopulationSubsystem* Population = Get(WorldContextObject);
	// a cutscene hides and freezes him: nobody may see or shoot him meanwhile
	return UKochCinematicSubsystem::IsCinematicPlaying(WorldContextObject)
		|| (Population && (Population->GetWorld()->GetTimeSeconds() < Population->GraceUntil || Population->IsGateBeatActive()));
}

bool UKochPopulationSubsystem::IsGateBeatActive() const
{
	IsGateWon(); // finds the encounter once
	const AKochGateEncounter* Gate = GateEncounter.Get();
	if (!Gate)
	{
		return false;
	}
	const EKochGateState GateState = Gate->GetEncounterState();
	return GateState == EKochGateState::Idle || GateState == EKochGateState::Refused || GateState == EKochGateState::Approach
		|| GateState == EKochGateState::Questioning;
}

void UKochPopulationSubsystem::ClearGuardsNear(const FVector& Location, float Radius)
{
	for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
	{
		AKochGuardSpawner* Spawner = Weak.Get();
		const AKochEnemyCharacter* Guard = Spawner ? Spawner->Guard.Get() : nullptr; // he may have walked here from afar
		if (Spawner && (FVector::Dist(Spawner->GetActorLocation(), Location) < Radius || (Guard && FVector::Dist(Guard->GetActorLocation(), Location) < Radius)))
		{
			DespawnGuard(*Spawner);
			Spawner->bKilled = true; // stays away for this run
		}
	}
}

void UKochPopulationSubsystem::BarkFallBack(const AActor& Speaker)
{
	Bark(static_cast<uint8>(EKochPopBark::FallBack), Speaker);
}

void UKochPopulationSubsystem::ResetPopulation()
{
	for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
	{
		if (AKochGuardSpawner* Spawner = Weak.Get())
		{
			DespawnGuard(*Spawner);
			Spawner->bKilled = false;
			Spawner->WaitUntil = 0.0;
		}
	}
	Corpses.Reset();
	bPlayerWasReloading = false;
	if (UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this))
	{
		Alert->SetAlertLevel(EKochAlertLevel::Calm);
	}
}
