// See KochNavigation.h.

#include "AI/KochNavigation.h"
#include "AI/Navigation/NavigationBounds.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "NavigationInvokerComponent.h"
#include "NavigationSystem.h"
#include "KochSimulator.h"

namespace
{
	constexpr float KochNavRemovalScale = 1.25f;                // hysteresis so tiles are not rebuilt at the edge
	const FVector KochNavAreaExtent(100000.0, 100000.0, 5000.0); // cm half size: 2 km square around the start
	constexpr uint32 KochNavBoundsId = 0x4B4E4156;              // "KNAV": one shared bounds entry for every caller

	/** The bounds request is protected; a using-declaration gives access to the exported function. */
	struct FKochNavigationBoundsAccess : UNavigationSystemV1
	{
		using UNavigationSystemV1::AddNavigationBoundsUpdateRequest;
	};
}

void KochNavigation::AddInvoker(AActor& Actor, float Radius)
{
	if (Actor.FindComponentByClass<UNavigationInvokerComponent>())
	{
		return;
	}
	UNavigationInvokerComponent* Invoker = NewObject<UNavigationInvokerComponent>(&Actor);
	Invoker->SetGenerationRadii(Radius, Radius * KochNavRemovalScale);
	Invoker->RegisterComponent();
}

void KochNavigation::EnsureRuntimeNavMesh(UWorld& World, const FVector& Center, FRuntimeNavState& State)
{
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
	if (State.bBuildRequested || !Nav || !Nav->IsActiveTilesGenerationEnabled() || Nav->GetDefaultNavDataInstance())
	{
		return;
	}
	if (!State.bAreaRegistered)
	{
		// A map without bounds volumes gets no navmesh: register an area from code. Only tiles near invokers are
		// built. Processed on the navigation system's next tick.
		FNavigationBoundsUpdateRequest Request;
		Request.NavBounds.UniqueID = KochNavBoundsId;
		Request.NavBounds.AreaBox = FBox::BuildAABB(Center, KochNavAreaExtent);
		Request.NavBounds.Level = World.PersistentLevel;
		Request.UpdateRequest = FNavigationBoundsUpdateRequest::Added;
		(Nav->*&FKochNavigationBoundsAccess::AddNavigationBoundsUpdateRequest)(Request);
		State.bAreaRegistered = true;
		return;
	}
	State.bBuildRequested = true;
	Nav->Build(); // spawns the missing navmesh actor now that there is somewhere to build
	UE_LOG(LogKochSimulator, Log, TEXT("Created navmesh data: %s"), *GetNameSafe(Nav->GetDefaultNavDataInstance()));
}

bool KochNavigation::HasNavMesh(const UWorld& World)
{
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
	return Nav && Nav->GetDefaultNavDataInstance();
}
