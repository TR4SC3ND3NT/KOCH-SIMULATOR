// Patrol route: a list of points (local, editable with widgets) walked in a loop or back and forth with a pause at
// each. Read by UKochPopulationSubsystem for spawners that reference it. Placed by Scripts/Unreal/ai/setup_prologue_ai.py.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KochPatrolRoute.generated.h"

UCLASS()
class KOCHSIMULATOR_API AKochPatrolRoute : public AActor
{
	GENERATED_BODY()

public:
	AKochPatrolRoute();

	int32 Num() const { return Points.Num(); }

	/** Point Index in world space (cm). */
	FVector GetWorldPoint(int32 Index) const;

	/** Index after Index; Direction (+1/-1) flips at the ends of a back-and-forth route. */
	int32 NextIndex(int32 Index, int32& Direction) const;

	/** Pause at a point (s), with its random variance. */
	float PickWaitTime() const;

protected:
	/** Route points relative to the actor (cm); the navmesh finds the way between them. */
	UPROPERTY(EditAnywhere, Category = "Koch|Patrol", meta = (MakeEditWidget = true))
	TArray<FVector> Points;

	/** True: last point leads back to the first. False: walk back along the route. */
	UPROPERTY(EditAnywhere, Category = "Koch|Patrol")
	bool bLoop = false;

	UPROPERTY(EditAnywhere, Category = "Koch|Patrol", meta = (ClampMin = 0, Units = "s"))
	float WaitTime = 3.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Patrol", meta = (ClampMin = 0, Units = "s"))
	float WaitTimeVariance = 1.5f;
};
