// One guard of the site population: posted at this spot (facing the arrow) or walking a patrol route. Spawned and
// despawned by distance by UKochPopulationSubsystem, which also keeps the runtime state below. Placed by
// Scripts/Unreal/ai/setup_prologue_ai.py.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KochGuardSpawner.generated.h"

class AKochEnemyCharacter;
class AKochPatrolRoute;
class UArrowComponent;

UCLASS()
class KOCHSIMULATOR_API AKochGuardSpawner : public AActor
{
	GENERATED_BODY()

public:
	AKochGuardSpawner();

	/** Enemy Blueprint (BP_Enemy_Guard, BP_Enemy_Interceptor, ...). */
	UPROPERTY(EditAnywhere, Category = "Koch|Population")
	TSubclassOf<AKochEnemyCharacter> GuardClass;

	/** Patrol route; none = a posted guard standing here. */
	UPROPERTY(EditAnywhere, Category = "Koch|Population")
	TObjectPtr<AKochPatrolRoute> Route;

	/** Spawns when the player comes this close (cm). */
	UPROPERTY(EditAnywhere, Category = "Koch|Population", meta = (ClampMin = 0, Units = "cm"))
	float ActivationRadius = 6000.0f;

	/** A calm, unseen guard is removed beyond this distance (cm) and comes back later. */
	UPROPERTY(EditAnywhere, Category = "Koch|Population", meta = (ClampMin = 0, Units = "cm"))
	float DespawnRadius = 8500.0f;

	/** Walking speed while calm (cm/s); 0 = the enemy's own speed. */
	UPROPERTY(EditAnywhere, Category = "Koch|Population", meta = (ClampMin = 0, Units = "cm/s"))
	float CalmWalkSpeed = 150.0f;

	/** Without a route: walks to random reachable points this far from his spawn spot (cm); 0 = posted. */
	UPROPERTY(EditAnywhere, Category = "Koch|Population", meta = (ClampMin = 0, Units = "cm"))
	float PatrolRadius = 0.0f;

	/** The editor height is only a hint: at spawn he is put on the navmesh or the nearest walkable ground below/above it. */
	UPROPERTY(EditAnywhere, Category = "Koch|Population")
	bool bProjectToGround = false;

	/** Spawns only once the gate encounter is won (campus guards stay out of the street and gate beats). */
	UPROPERTY(EditAnywhere, Category = "Koch|Population")
	bool bAfterGate = false;

	/** Random body scale range (look variety; 1 = as authored). */
	UPROPERTY(EditAnywhere, Category = "Koch|Population", meta = (ClampMin = 0.8, ClampMax = 1.2))
	FVector2D BodyScaleRange = FVector2D(1.0, 1.0);

	// Runtime state, owned by UKochPopulationSubsystem.
	TWeakObjectPtr<AKochEnemyCharacter> Guard;
	bool bKilled = false;
	int32 RouteIndex = 0;
	int32 RouteDirection = 1;
	double WaitUntil = 0.0;
	/** Resolved ground spot (feet) of the last spawn; patrol centre. */
	FVector Home = FVector::ZeroVector;
	int32 FailedSpawns = 0;
	/** Last spot where he stood on the ground (fall-through recovery). */
	FVector LastGoodLocation = FVector::ZeroVector;
	double FallingSince = -1.0;
	/** Posted guards face this way (picked open at spawn, not into a wall). */
	float PostYaw = 0.0f;
	/** Progress check while walking to his anchor (stuck recovery). */
	FVector ProgressLocation = FVector::ZeroVector;
	double ProgressTime = 0.0;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	TObjectPtr<UArrowComponent> Arrow;
#endif
};
