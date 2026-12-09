// Keeps one enemy of each listed class alive at a random reachable spot (inside a configured area, else near the
// player); used by game/PIE worlds. Opt-in: off while EnemyClasses is empty.
// Set it in a Game ini, section [/Script/KochSimulator.KochEnemySpawnSubsystem], one "+EnemyClasses=" line per enemy.
// Maps without a built navmesh also need invoker navigation in Engine ini (bGenerateNavigationOnlyAroundNavigationInvokers, Dynamic Recast).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochNavigation.h"
#include "KochEnemySpawnSubsystem.generated.h"

class AKochEnemyCharacter;
class UBlendSpace;

/** One enemy the subsystem keeps alive. */
USTRUCT()
struct FKochSpawnSlot
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UClass> Class;

	TWeakObjectPtr<AKochEnemyCharacter> Enemy;
	double NextSpawnTime = 0.0;
	int32 FailedAttempts = 0;
	bool bWaitingForRespawn = false;
};

/** A passive KOCH staff member placed at a fixed spot (gate guard, hall staff): ignores the player and patrols nearby. */
USTRUCT()
struct FKochStaffSpawn
{
	GENERATED_BODY()

	UPROPERTY()
	TSoftClassPtr<AKochEnemyCharacter> Class;

	/** X/Y of the spot; Z is the height the ground trace starts from (cm). */
	UPROPERTY()
	FVector Location = FVector::ZeroVector;

	UPROPERTY()
	float Yaw = 0.0f;

	/** 0 = stands still; otherwise walks to random points within this radius (cm). */
	UPROPERTY()
	float PatrolRadius = 0.0f;

	/** Points to walk to one after the other (then back to the first): rooms, stairs, floors. Overrides PatrolRadius. */
	UPROPERTY()
	TArray<FVector> Route;
};

UCLASS(config = Game)
class KOCHSIMULATOR_API UKochEnemySpawnSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

protected:

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:

	/** 1 Hz timer: keeps navmesh around the player and spawns or respawns the enemies. */
	void Update();

	/** One spawn attempt; fails while navmesh tiles around the player are still building. */
	bool TrySpawn(const APawn& Player, FKochSpawnSlot& Slot);

	/** Creates a navmesh once if the map has none (invoker navigation only). */
	void EnsureNavMesh(const APawn& Player);

	/** Asks for navmesh tiles around an actor (no effect unless invoker navigation is enabled). */
	void AddNavInvoker(AActor& Actor, float Radius) const;

	/** Places the configured staff once, then sends the patrolling ones to new spots now and then. */
	void UpdateStaff(const APawn& Player);

	/** A random walkable spot inside the spawn area from which the player can be reached on foot. */
	bool PickAreaPoint(const FVector& PlayerNavLocation, FVector& OutLocation) const;

	/** Enemies to spawn; empty disables the subsystem. */
	UPROPERTY(config)
	TArray<TSoftClassPtr<AKochEnemyCharacter>> EnemyClasses;

	/**
	 * Closest spawn to the player (cm); keep it beyond the enemy's sight range (3500 at Medium) for a head start.
	 * MaxSpawnDistance only applies without a spawn area.
	 */
	UPROPERTY(config)
	float MinSpawnDistance = 1000.0f;

	UPROPERTY(config)
	float MaxSpawnDistance = 2000.0f;

	/** Optional spawn grounds: on this map (short name) the enemy appears inside this world XY box (cm). */
	UPROPERTY(config)
	FString SpawnAreaMap;

	UPROPERTY(config)
	FVector2D SpawnAreaCenter = FVector2D::ZeroVector;

	UPROPERTY(config)
	FVector2D SpawnAreaHalfSize = FVector2D::ZeroVector;

	/** Passive staff placed once at the start (only on SpawnAreaMap). */
	UPROPERTY(config)
	TArray<FKochStaffSpawn> StaffSpawns;

	/** Unarmed locomotion blend space for staff (idle to walk by speed), and their walking speed (cm/s). */
	UPROPERTY(config)
	TSoftObjectPtr<UBlendSpace> StaffLocomotion;

	UPROPERTY(config)
	float StaffWalkSpeed = 130.0f;

	/** Pause between the enemy's death and the next spawn (s). */
	UPROPERTY(config)
	float RespawnDelay = 10.0f;

	/** Navmesh tile generation radius around the player and the enemy (cm). */
	UPROPERTY(config)
	float NavRadius = 4000.0f;

	UPROPERTY(Transient)
	TArray<FKochSpawnSlot> Slots;

	struct FStaffMember
	{
		TWeakObjectPtr<AKochEnemyCharacter> Actor;
		FVector Home = FVector::ZeroVector;
		float PatrolRadius = 0.0f;
		TArray<FVector> Route;
		int32 RouteIndex = 0;
		double NextPatrol = 0.0;
	};
	TArray<FStaffMember> Staff;
	bool bStaffPlaced = false;

	TWeakObjectPtr<APawn> LastPlayer;
	/** Invisible actor that keeps navmesh built over the spawn area. */
	TWeakObjectPtr<AActor> AreaAnchor;
	bool bUseSpawnArea = false;
	FTimerHandle UpdateTimer;
	bool bSpawnEnabled = false;
	KochNavigation::FRuntimeNavState NavState;
};
