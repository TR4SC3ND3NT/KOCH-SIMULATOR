// Run state for checkpoints: the active respawn point, the player's death ("Player.Died") and respawn.
// AKochSimulatorGameMode asks FindRespawnPoint; the gate encounter and the population reset on OnPlayerRespawned.
// The respawn itself is AShooterPlayerController's (new pawn when the dead one is destroyed). Owner: R3 AI.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Combat/KochKillFeedSubsystem.h"
#include "KochCheckpointSubsystem.generated.h"

class AKochCheckpoint;
class APawn;
class APlayerController;

DECLARE_MULTICAST_DELEGATE_OneParam(FKochPlayerRespawned, APawn* /*NewPawn*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FKochCheckpointReached, AKochCheckpoint* /*Checkpoint*/);

UCLASS()
class KOCHSIMULATOR_API UKochCheckpointSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Null outside game/PIE worlds. */
	static UKochCheckpointSubsystem* Get(const UObject* WorldContextObject);

	/** The active checkpoint actor, or null when none was reached (then the normal start applies). */
	static AActor* FindRespawnPoint(const UObject* WorldContextObject);

	/** Makes Checkpoint the respawn point unless a later one (higher Order) is already active. */
	void ReachCheckpoint(AKochCheckpoint* Checkpoint);

	AKochCheckpoint* GetActiveCheckpoint() const { return Active.Get(); }

	/** Save restore: marks Checkpoint reached and, if it is later than the active one, active; no event, no autosave. */
	void RestoreCheckpoint(AKochCheckpoint* Checkpoint);

	/** The loaded checkpoint with this save id (AKochCheckpoint::GetSaveId), or null. */
	AKochCheckpoint* FindCheckpointById(FName SaveId) const;

	/** Where the HUD waypoint points: the lowest-order unreached waypoint checkpoint after the active one. */
	bool GetNextWaypoint(FVector& OutLocation);

	/** The player got a new pawn after dying; scripted beats and the population reset themselves. */
	FKochPlayerRespawned OnPlayerRespawned;

	/** A respawn checkpoint became the active one by the player walking in (not by a restore). The save system listens. */
	FKochCheckpointReached OnCheckpointReached;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	UFUNCTION()
	void HandleKill(const FKochKillInfo& Kill);

	UFUNCTION()
	void HandlePossessedPawnChanged(APawn* OldPawn, APawn* NewPawn);

	/** Someone else (the player controller) reported Player.Died: do not report it again. */
	UFUNCTION()
	void HandleStoryEvent(FName EventName);

	/** Retries until the first local player controller exists. */
	void TryBindPlayerController();
	void ReportPlayerDied();

	/** Highest reached checkpoint that no aware enemy watches (else the highest). */
	AKochCheckpoint* PickRespawnCheckpoint() const;

	TWeakObjectPtr<AKochCheckpoint> Active;
	TArray<TWeakObjectPtr<AKochCheckpoint>> Reached;
	TArray<TWeakObjectPtr<AKochCheckpoint>> Waypoints; // by Order, for GetNextWaypoint
	bool bWaypointsScanned = false;
	TWeakObjectPtr<APlayerController> BoundController;
	FTimerHandle BindTimer;
	bool bHadPawn = false;
	bool bDeathReported = false;
};
