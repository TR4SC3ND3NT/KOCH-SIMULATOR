// See KochEnemySpawnSubsystem.h.

#include "KochEnemySpawnSubsystem.h"
#include "KochEnemyCharacter.h"
#include "KochAwarenessComponent.h"
#include "Perception/AIPerceptionSystem.h"
#include "Perception/AISense_Sight.h"
#include "Components/CapsuleComponent.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "AI/Navigation/NavigationBounds.h"
#include "Engine/Level.h"
#include "Animation/BlendSpace.h"
#include "Engine/TargetPoint.h"
#include "NavigationInvokerComponent.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogKochSpawn, Log, All);

namespace
{
	constexpr float UpdateInterval = 1.0f;       // s
	constexpr int32 PointsPerAttempt = 40;
	constexpr int32 HiddenOnlyPoints = 30;       // the first N samples must be out of the player's sight
	constexpr float NavRemovalScale = 1.25f;     // hysteresis so tiles are not rebuilt at the edge
	constexpr int32 FailureLogPeriod = 10;       // attempts between "still waiting" log lines
	const FVector NavProjectExtent(300.0, 300.0, 400.0); // cm
	const FVector NavAreaExtent(100000.0, 100000.0, 5000.0); // cm half size: 2 km square around the start
	const FVector AreaProjectExtent(100.0, 100.0, 1500.0);   // cm; tall: the area's ground height differs (terraces)
	constexpr float AreaConnectMargin = 4500.0f;             // cm of extra navmesh so the area joins the player's tiles

	/** The bounds request is protected; a using-declaration gives access to the exported function. */
	struct FKochNavBoundsAccess : UNavigationSystemV1
	{
		using UNavigationSystemV1::AddNavigationBoundsUpdateRequest;
	};
}

bool UKochEnemySpawnSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochEnemySpawnSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (EnemyClasses.IsEmpty() || InWorld.GetNetMode() == NM_Client)
	{
		return;
	}
	// Maps with hand-placed enemies (test maps) keep their own setup; they still get navmesh invokers below.
	bSpawnEnabled = !TActorIterator<AKochEnemyCharacter>(&InWorld);
	if (!bSpawnEnabled)
	{
		UE_LOG(LogKochSpawn, Log, TEXT("Map already has an enemy; random spawn is off."));
	}
	for (const TSoftClassPtr<AKochEnemyCharacter>& EnemyClass : EnemyClasses)
	{
		if (UClass* Loaded = EnemyClass.LoadSynchronous())
		{
			Slots.AddDefaulted_GetRef().Class = Loaded;
		}
		else
		{
			UE_LOG(LogKochSpawn, Warning, TEXT("Cannot load enemy class %s"), *EnemyClass.ToString());
		}
	}
	bUseSpawnArea = !SpawnAreaHalfSize.IsZero() && UGameplayStatics::GetCurrentLevelName(&InWorld, true) == SpawnAreaMap;
	InWorld.GetTimerManager().SetTimer(UpdateTimer, this, &UKochEnemySpawnSubsystem::Update, UpdateInterval, true);
}

void UKochEnemySpawnSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(UpdateTimer);
	}
	Super::Deinitialize();
}

void UKochEnemySpawnSubsystem::Update()
{
	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Player)
	{
		return;
	}
	AddNavInvoker(*Player, NavRadius); // checked every time: a respawned player is a new pawn
	EnsureNavMesh(*Player);
	// The sight sense starts with the first enemy; a player pawn that already exists then is not picked up by
	// itself, so register it (repeating is harmless).
	UAIPerceptionSystem::RegisterPerceptionStimuliSource(this, UAISense_Sight::StaticClass(), Player);

	UpdateStaff(*Player);

	if (!bSpawnEnabled)
	{
		// With invoker navigation, hand-placed enemies also need tiles around them.
		for (TActorIterator<AKochEnemyCharacter> It(GetWorld()); It; ++It)
		{
			AddNavInvoker(**It, NavRadius);
		}
		return;
	}

	// The player respawned: remove the old enemies so none waits at the start; new ones follow after RespawnDelay.
	if (!LastPlayer.IsExplicitlyNull() && LastPlayer.Get() != Player)
	{
		for (FKochSpawnSlot& Slot : Slots)
		{
			if (AKochEnemyCharacter* Old = Slot.Enemy.Get())
			{
				Old->Destroy();
			}
		}
	}
	LastPlayer = Player;

	if (bUseSpawnArea && !AreaAnchor.IsValid())
	{
		const FVector Center(SpawnAreaCenter.X, SpawnAreaCenter.Y, Player->GetActorLocation().Z);
		if (ATargetPoint* Anchor = GetWorld()->SpawnActor<ATargetPoint>(Center, FRotator::ZeroRotator))
		{
			AddNavInvoker(*Anchor, SpawnAreaHalfSize.Size() + AreaConnectMargin);
			AreaAnchor = Anchor;
		}
	}

	const double Now = GetWorld()->GetTimeSeconds();
	for (FKochSpawnSlot& Slot : Slots)
	{
		const AKochEnemyCharacter* Current = Slot.Enemy.Get();
		if (Current && Current->IsAlive())
		{
			continue;
		}
		if (!Slot.Enemy.IsExplicitlyNull() && !Slot.bWaitingForRespawn)
		{
			Slot.bWaitingForRespawn = true; // died (or was destroyed) since the last update
			Slot.NextSpawnTime = Now + RespawnDelay;
		}
		if (Now >= Slot.NextSpawnTime && !TrySpawn(*Player, Slot) && Slot.FailedAttempts++ % FailureLogPeriod == 0)
		{
			UE_LOG(LogKochSpawn, Log, TEXT("No spawn point yet for %s (attempt %d); waiting for navmesh."),
				*GetNameSafe(Slot.Class), Slot.FailedAttempts);
		}
	}
}

bool UKochEnemySpawnSubsystem::TrySpawn(const APawn& Player, FKochSpawnSlot& Slot)
{
	UWorld* World = GetWorld();
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	FNavLocation Origin;
	if (!Nav || !Nav->ProjectPointToNavigation(Player.GetActorLocation(), Origin, NavProjectExtent))
	{
		return false;
	}

	const ACharacter* Defaults = Slot.Class->GetDefaultObject<ACharacter>();
	const float HalfHeight = Defaults->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	const FVector PlayerEye = Player.GetPawnViewLocation();
	const FCollisionQueryParams SightParams(SCENE_QUERY_STAT(KochSpawnSight), false, &Player);

	for (int32 Sample = 0; Sample < PointsPerAttempt; ++Sample)
	{
		// Reachable = connected to the player's navmesh, so the enemy can always walk to the player.
		FVector Ground;
		if (bUseSpawnArea)
		{
			if (!PickAreaPoint(Origin.Location, Ground))
			{
				continue;
			}
		}
		else
		{
			FNavLocation Point;
			if (!Nav->GetRandomReachablePointInRadius(Origin.Location, MaxSpawnDistance, Point)
				|| FVector::Dist2D(Point.Location, Origin.Location) < MinSpawnDistance)
			{
				continue;
			}
			Ground = Point.Location;
		}
		const FVector SpawnLocation = Ground + FVector(0.0, 0.0, HalfHeight);
		if (Sample < HiddenOnlyPoints && !World->LineTraceTestByChannel(PlayerEye, SpawnLocation, ECC_Visibility, SightParams))
		{
			continue; // do not pop up in plain view
		}

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding;
		const FRotator Rotation(0.0f, FMath::FRandRange(0.0f, 360.0f), 0.0f);
		AKochEnemyCharacter* Spawned = World->SpawnActor<AKochEnemyCharacter>(Slot.Class, SpawnLocation, Rotation, Params);
		if (!Spawned)
		{
			continue;
		}
		AddNavInvoker(*Spawned, NavRadius);
		Slot.Enemy = Spawned;
		Slot.bWaitingForRespawn = false;
		UE_LOG(LogKochSpawn, Log, TEXT("Spawned %s at %s, %.0f cm from the player (attempt %d, controller %s)."),
			*Spawned->GetName(), *SpawnLocation.ToCompactString(), FVector::Dist(SpawnLocation, Player.GetActorLocation()),
			Slot.FailedAttempts + 1, *GetNameSafe(Spawned->GetController()));
		Slot.FailedAttempts = 0;
		return true;
	}
	return false;
}

void UKochEnemySpawnSubsystem::UpdateStaff(const APawn& Player)
{
	if (!bUseSpawnArea || StaffSpawns.IsEmpty()) // staff spots are coordinates of SpawnAreaMap
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!bStaffPlaced)
	{
		bStaffPlaced = true;
		for (const FKochStaffSpawn& Entry : StaffSpawns)
		{
			UClass* Class = Entry.Class.LoadSynchronous();
			if (!Class)
			{
				continue;
			}
			FHitResult Floor;
			const FVector From(Entry.Location.X, Entry.Location.Y, Entry.Location.Z);
			if (!World->LineTraceSingleByChannel(Floor, From, From - FVector(0.0, 0.0, 3000.0), ECC_Visibility))
			{
				UE_LOG(LogKochSpawn, Warning, TEXT("No ground under staff spot %s"), *From.ToCompactString());
				continue;
			}
			const float HalfHeight = Class->GetDefaultObject<ACharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
			AKochEnemyCharacter* Member = World->SpawnActor<AKochEnemyCharacter>(
				Class, Floor.ImpactPoint + FVector(0.0, 0.0, HalfHeight), FRotator(0.0, Entry.Yaw, 0.0), Params);
			if (!Member)
			{
				continue;
			}
			Member->GetAwareness()->TargetTag = FName("Staff"); // nothing carries this tag: he never hunts the player
			Member->SetStaffMode(StaffLocomotion.LoadSynchronous(), StaffWalkSpeed);
			AddNavInvoker(*Member, NavRadius);
			FStaffMember& Record = Staff.AddDefaulted_GetRef();
			Record.Actor = Member;
			Record.Home = Floor.ImpactPoint;
			Record.PatrolRadius = Entry.PatrolRadius;
			Record.Route = Entry.Route;
			Record.NextPatrol = World->GetTimeSeconds() + FMath::FRandRange(3.0, 8.0);
			UE_LOG(LogKochSpawn, Log, TEXT("Staff %s placed at %s"), *Member->GetName(), *Floor.ImpactPoint.ToCompactString());
		}
	}

	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const double Now = World->GetTimeSeconds();
	for (FStaffMember& Member : Staff)
	{
		AKochEnemyCharacter* Actor = Member.Actor.Get();
		if (!Actor || !Actor->IsAlive() || (Member.PatrolRadius <= 0.0f && Member.Route.IsEmpty()) || Now < Member.NextPatrol || !Nav)
		{
			continue;
		}
		FNavLocation Point;
		bool bFound = false;
		if (!Member.Route.IsEmpty())
		{
			// next stop on the route (rooms, stairs, floors); the navmesh finds the way
			Member.RouteIndex = (Member.RouteIndex + 1) % Member.Route.Num();
			bFound = Nav->ProjectPointToNavigation(Member.Route[Member.RouteIndex], Point, FVector(250.0, 250.0, 300.0));
			Member.NextPatrol = Now + FMath::FRandRange(11.0, 18.0); // long enough to arrive and pause
		}
		else
		{
			bFound = Nav->GetRandomReachablePointInRadius(Member.Home, Member.PatrolRadius, Point);
			Member.NextPatrol = Now + FMath::FRandRange(6.0, 14.0);
		}
		if (bFound)
		{
			Actor->SetAnchorLocation(Point.Location); // while unaware he walks to his anchor
		}
	}
}

bool UKochEnemySpawnSubsystem::PickAreaPoint(const FVector& PlayerNavLocation, FVector& OutLocation) const
{
	UWorld* World = GetWorld();
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const FVector Candidate(
		SpawnAreaCenter.X + FMath::FRandRange(-SpawnAreaHalfSize.X, SpawnAreaHalfSize.X),
		SpawnAreaCenter.Y + FMath::FRandRange(-SpawnAreaHalfSize.Y, SpawnAreaHalfSize.Y),
		PlayerNavLocation.Z);
	FNavLocation Point;
	if (!Nav || !Nav->ProjectPointToNavigation(Candidate, Point, AreaProjectExtent)
		|| FVector::Dist2D(Point.Location, PlayerNavLocation) < MinSpawnDistance)
	{
		return false;
	}
	// A complete path rules out roofs, sealed rooms and areas whose navmesh is still building.
	const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(World, Point.Location, PlayerNavLocation);
	if (!Path || !Path->IsValid() || Path->IsPartial())
	{
		return false;
	}
	OutLocation = Point.Location;
	return true;
}

void UKochEnemySpawnSubsystem::EnsureNavMesh(const APawn& Player)
{
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (bNavBuildRequested || !Nav || !Nav->IsActiveTilesGenerationEnabled() || Nav->GetDefaultNavDataInstance())
	{
		return;
	}
	if (!bNavAreaRegistered)
	{
		// A map without bounds volumes gets no navmesh: register an area around the player from code.
		// Only the tiles near invokers are built. Processed on the navigation system's next tick.
		FNavigationBoundsUpdateRequest Request;
		Request.NavBounds.UniqueID = GetUniqueID();
		Request.NavBounds.AreaBox = FBox::BuildAABB(Player.GetActorLocation(), NavAreaExtent);
		Request.NavBounds.Level = GetWorld()->PersistentLevel;
		Request.UpdateRequest = FNavigationBoundsUpdateRequest::Added;
		(Nav->*&FKochNavBoundsAccess::AddNavigationBoundsUpdateRequest)(Request);
		bNavAreaRegistered = true;
		return;
	}
	bNavBuildRequested = true;
	Nav->Build(); // spawns the missing navmesh actor now that there is somewhere to build
	UE_LOG(LogKochSpawn, Log, TEXT("Created navmesh data: %s"), *GetNameSafe(Nav->GetDefaultNavDataInstance()));
}

void UKochEnemySpawnSubsystem::AddNavInvoker(AActor& Actor, float Radius) const
{
	if (Actor.FindComponentByClass<UNavigationInvokerComponent>())
	{
		return;
	}
	UNavigationInvokerComponent* Invoker = NewObject<UNavigationInvokerComponent>(&Actor);
	Invoker->SetGenerationRadii(Radius, Radius * NavRemovalScale);
	Invoker->RegisterComponent();
}
