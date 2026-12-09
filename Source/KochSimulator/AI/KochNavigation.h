// Runtime navmesh helpers for maps without a baked navmesh (invoker navigation, Dynamic Recast in Engine ini).
// Used by UKochEnemySpawnSubsystem and UKochPopulationSubsystem.

#pragma once

#include "CoreMinimal.h"

class AActor;
class UWorld;

namespace KochNavigation
{
	/** Per-caller progress of the one-time navmesh creation (bounds first, build on a later call). */
	struct FRuntimeNavState
	{
		bool bAreaRegistered = false;
		bool bBuildRequested = false;
	};

	/** Asks for navmesh tiles around Actor (no effect unless invoker navigation is enabled). Once per actor. */
	KOCHSIMULATOR_API void AddInvoker(AActor& Actor, float Radius);

	/**
	 * Creates the navmesh once if the map has none (invoker navigation only): registers a 2 km bounds area around
	 * Center from code, then builds on the next call. Callers share one bounds ID, so repeated calls are harmless.
	 */
	KOCHSIMULATOR_API void EnsureRuntimeNavMesh(UWorld& World, const FVector& Center, FRuntimeNavState& State);

	/** True when the world has navmesh data that AI can path on. */
	KOCHSIMULATOR_API bool HasNavMesh(const UWorld& World);
}
