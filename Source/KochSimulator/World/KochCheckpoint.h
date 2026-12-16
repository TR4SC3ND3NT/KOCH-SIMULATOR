// Checkpoint trigger: when the player walks into the box it becomes the respawn point (highest Order wins) and may fire
// a story event ("Prologue.End") and set an objective. Placed by Scripts/Unreal/ai/setup_prologue_ai.py. Owner: R3 AI.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KochCheckpoint.generated.h"

class UBoxComponent;
class UArrowComponent;
class UPrimitiveComponent;

UCLASS()
class KOCHSIMULATOR_API AKochCheckpoint : public AActor
{
	GENERATED_BODY()

public:
	AKochCheckpoint();

	int32 GetOrder() const { return Order; }
	bool IsRespawnPoint() const { return bIsRespawnPoint; }

	/** Id in the save file: SaveId, else "CP<Order>" (orders are unique along the route; actor labels are editor-only). */
	FName GetSaveId() const;

	/** Location name for the Chapters menu and the loading screen: Caption, else a name from the known route orders. */
	FText GetCaption() const;

	/** Reaching it autosaves (false for the end of the prologue: there is nothing left to continue). */
	bool ShouldSave() const;

	/** Save restore: counts as reached without firing its story event or objective again. */
	void MarkReached() { bReached = true; }

	/** Still waiting to drop the respawn spot onto the ground (its height is only a hint). */
	bool NeedsGroundProjection() const { return bProjectToGround; }

	/** Moves the respawn spot 100 cm above Floor (a ground hit) and stops projecting. */
	void SettleAboveFloor(const FVector& Floor);

	bool IsReached() const { return bReached; }

	/** Shown as the HUD waypoint while it is the next unreached one on the route. */
	bool IsWaypoint() const { return bWaypoint; }

	/** RequiredEvent has fired this run (or none is required): the checkpoint can be reached. */
	bool IsOpen() const;

protected:
	virtual void BeginPlay() override;

	UFUNCTION()
	void HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	/** Root: the player respawns at its centre with the actor's yaw, so keep the centre ~100 cm above the ground. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Checkpoint")
	TObjectPtr<UBoxComponent> Trigger;

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	TObjectPtr<UArrowComponent> Arrow;
#endif

	/** Progress along the slice; a lower checkpoint never replaces a higher one. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Checkpoint")
	int32 Order = 0;

	/** False = trigger only (story event / objective), the respawn point stays where it was. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Checkpoint")
	bool bIsRespawnPoint = true;

	/** Fired once per play when reached (e.g. "Prologue.End"); None = nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Checkpoint")
	FName StoryEvent;

	/** The editor height is a hint: when reached, the respawn spot drops onto the ground below (trigger is tall). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Checkpoint")
	bool bProjectToGround = false;

	/** Set when reached; empty = unchanged. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Checkpoint")
	FText Objective;

	/** Stable id for save files; None = "CP<Order>". */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Checkpoint|Save")
	FName SaveId;

	/** Plain location name ("Alley"), no lore; empty = derived from Order. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Checkpoint|Save")
	FText Caption;

	/** False: reaching it never autosaves. The checkpoint that fires "Prologue.End" never saves either way. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Checkpoint|Save")
	bool bSaveGame = true;

	/** Walking in does nothing until this story event fired (e.g. "Finale.Won" for the doors after a hold-out). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Checkpoint")
	FName RequiredEvent;

	/** The HUD points at it while it is the next unreached checkpoint (Order) on the route. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Checkpoint")
	bool bWaypoint = true;

private:
	/** Re-checks the overlap when RequiredEvent fires while the player already stands inside. */
	UFUNCTION()
	void HandleStoryEvent(FName EventName);

	bool bReached = false;
	bool bOpened = false;
};
