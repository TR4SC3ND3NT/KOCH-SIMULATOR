// Site population director (prologue and later the campus): spawns/despawns spawner guards by distance (at most
// KochPopMaxActiveGuards near the player), walks patrol routes, cools the site alert down (Alarm -> Search -> Calm),
// sends nearby guards to alarms and bodies, pushes engaged guards when the player reloads, and shows guard barks.
// Runs on a 0.25 s timer only in worlds with AKochGuardSpawner actors. Owner: R3 AI.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AI/KochAlertSubsystem.h"
#include "AI/KochEnemyTypes.h"
#include "AI/KochNavigation.h"
#include "KochPopulationSubsystem.generated.h"

class AKochEnemyCharacter;
class AKochGuardSpawner;
class APawn;
class UKochAwarenessComponent;

UCLASS()
class KOCHSIMULATOR_API UKochPopulationSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Null outside game/PIE worlds. */
	static UKochPopulationSubsystem* Get(const UObject* WorldContextObject);

	void RegisterSpawner(AKochGuardSpawner* Spawner);
	/** bDespawnGuard: also remove its living guard (spawner removed during play). */
	void UnregisterSpawner(AKochGuardSpawner* Spawner, bool bDespawnGuard);

	/** Removes every spawned guard and body, calms the site; guards come back by distance. Called on player respawn. */
	void ResetPopulation();

	/** Living spawned guards right now. */
	int32 GetActiveGuardCount() const;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	void Update();
	void UpdateSpawning(APawn& Player);
	void UpdatePatrol(AKochGuardSpawner& Spawner, AKochEnemyCharacter& Guard, double Now);
	void UpdateSiteAlert(double Now);
	void CollectCorpses();
	void CheckCorpses();
	void UpdateReloadRush(const APawn& Player);
	void SpawnGuard(AKochGuardSpawner& Spawner, APawn& Player);
	void DespawnGuard(AKochGuardSpawner& Spawner);
	/** Calm guards near Location (within Radius) go and search there. */
	void SendSearchOrders(const FVector& Location, float Radius);
	/** Line = EKochPopBark (cpp); throttled and only near the player. */
	void Bark(uint8 Line, const AActor& Speaker);

	void HandleGuardStateChanged(UKochAwarenessComponent* Source, EKochAwareness OldState, EKochAwareness NewState);
	void HandlePlayerRespawned(APawn* NewPawn);

	UFUNCTION()
	void HandleAlertChanged(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel);

	struct FKochCorpseRecord
	{
		TWeakObjectPtr<AActor> Actor;
		bool bDiscovered = false;
	};

	TArray<TWeakObjectPtr<AKochGuardSpawner>> Spawners;
	TArray<FKochCorpseRecord> Corpses;
	KochNavigation::FRuntimeNavState NavState;
	FTimerHandle UpdateTimer;
	FDelegateHandle RespawnHandle;
	double NextCorpseScanTime = 0.0;
	double NextCorpseCheckTime = 0.0;
	double LastBarkTime = -1.0e9;
	bool bPlayerWasReloading = false;
	bool bWarnedNoNavMesh = false;
};
