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

	/**
	 * True while enemies must not see or shoot the player: respawn grace (until he fires) or the gate beat before it is
	 * resolved (the questioning stays a calm, readable scene).
	 */
	static bool IsPlayerShielded(const UObject* WorldContextObject);

	/** Removes spawned guards near Location for the rest of the run (boss arena: a duel, not a crowd). */
	void ClearGuardsNear(const FVector& Location, float Radius);

	/** While true nobody new is spawned: a staged fight brings its own crowd (frame budget, readable fight). */
	void HoldSpawning(bool bHold) { bSpawningHeld = bHold; }

	/** "Falling back" bark (hurt enemy), throttled like the others. */
	void BarkFallBack(const AActor& Speaker);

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
	/** The player's gunfire reaches every enemy within KochPopGunfireRange, whatever perception heard. */
	void UpdateGunfire(APawn& Player);
	/** Close-range line of sight fallback for every armed enemy (perception can miss). */
	void UpdateDirectSight(APawn& Player);
	/** Fall-through and stuck recovery for spawned guards. */
	void UpdateGuardSafety(AKochGuardSpawner& Spawner, AKochEnemyCharacter& Guard, double Now);
	/** koch.AIDebug 1: one log line per enemy every 2 s. */
	void DumpDebug(const APawn& Player) const;
	bool IsGateWon() const;
	/** Refusal, approach or questioning running. */
	bool IsGateBeatActive() const;
	/** Respawn: calm everyone, clear guards near the new pawn, start the grace period. Dead guards stay dead. */
	void SettleAfterRespawn(const APawn& NewPawn);
	/** Far enough and out of the player's sight to appear. */
	bool CanSpawnUnseen(const AKochGuardSpawner& Spawner, const APawn& Player) const;
	/** Feet location for a spawn near Hint: navmesh, else the walkable ground nearest the hint height. False = not yet. */
	bool ResolveSpawnPoint(const FVector& Hint, float HalfHeight, FVector& OutFeet) const;
	/** Yaw (deg) with the most free space from Feet, preferring Preferred when it is not facing a wall. */
	float PickOpenYaw(const FVector& Feet, float Preferred) const;
	/** New random patrol point around Spawner.Home. */
	void PickPatrolPoint(AKochGuardSpawner& Spawner, AKochEnemyCharacter& Guard) const;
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
	double LastGunfireTime = -1.0e9;
	double GraceUntil = 0.0;
	double NextDebugTime = 0.0;
	mutable TWeakObjectPtr<class AKochGateEncounter> GateEncounter;
	mutable bool bGateSearched = false;
	bool bWarnedNoNavMesh = false;
	bool bSpawningHeld = false;
};
