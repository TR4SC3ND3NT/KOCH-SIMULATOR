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

	// Runtime state, owned by UKochPopulationSubsystem.
	TWeakObjectPtr<AKochEnemyCharacter> Guard;
	bool bKilled = false;
	int32 RouteIndex = 0;
	int32 RouteDirection = 1;
	double WaitUntil = 0.0;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	TObjectPtr<UArrowComponent> Arrow;
#endif
};
