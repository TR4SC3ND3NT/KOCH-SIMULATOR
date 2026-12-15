// The one save file (slot "KochSave"): every reached checkpoint is a chapter with the run state at that moment and a
// viewport thumbnail; Continue = the last chapter saved. Written and read by UKochSaveSubsystem. Owner: R2 (game shell).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "UObject/SoftObjectPath.h"
#include "KochSaveGame.generated.h"

/** One carried gun: its slot (EKochItemSlot), class and rounds. */
USTRUCT()
struct FKochSavedWeapon
{
	GENERATED_BODY()

	/** EKochItemSlot as a byte (Primary 0 .. Heavy 6). */
	UPROPERTY(SaveGame)
	uint8 Slot = 0;

	UPROPERTY(SaveGame)
	FSoftClassPath WeaponClass;

	UPROPERTY(SaveGame)
	int32 Magazine = 0;

	UPROPERTY(SaveGame)
	int32 Reserve = 0;
};

/** What a restore needs: where, which story beats happened, what the player carried. */
USTRUCT()
struct FKochSavedRun
{
	GENERATED_BODY()

	/** The checkpoint's save id (AKochCheckpoint::GetSaveId) and its order along the route. */
	UPROPERTY(SaveGame)
	FName CheckpointId;

	UPROPERTY(SaveGame)
	int32 CheckpointOrder = 0;

	/** Map the run was on (the prologue map). */
	UPROPERTY(SaveGame)
	FSoftObjectPath Map;

	UPROPERTY(SaveGame)
	FText Objective;

	/** EKochDifficulty as a byte. */
	UPROPERTY(SaveGame)
	uint8 Difficulty = 1;

	/** Story events fired in the run before this checkpoint (Player.Died excluded). */
	UPROPERTY(SaveGame)
	TArray<FName> FiredEvents;

	UPROPERTY(SaveGame)
	TArray<FKochSavedWeapon> Weapons;

	/** 0..1; kept for the menu and later use: a restore starts at full health like a respawn. */
	UPROPERTY(SaveGame)
	float HealthFraction = 1.0f;

	/** Seconds of play in the run up to this save. */
	UPROPERTY(SaveGame)
	float PlaytimeSeconds = 0.0f;
};

/** A reached checkpoint, replayable from the Chapters menu. */
USTRUCT()
struct FKochSavedChapter
{
	GENERATED_BODY()

	/** Plain location name ("Alley"), not lore. */
	UPROPERTY(SaveGame)
	FText Caption;

	/** JPEG, ~480x270, the game view (no UI) right after the checkpoint was reached. Empty if the capture failed. */
	UPROPERTY(SaveGame)
	TArray<uint8> Thumbnail;

	UPROPERTY(SaveGame)
	FDateTime SavedAt;

	UPROPERTY(SaveGame)
	FKochSavedRun Run;
};

UCLASS()
class KOCHSIMULATOR_API UKochSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	/** Bump when the layout changes in a way old files cannot load; older files are then ignored. */
	static constexpr int32 LatestVersion = 1;

	UPROPERTY(SaveGame)
	int32 Version = LatestVersion;

	/** Chapter Continue loads (the last checkpoint reached in the last run). None = nothing to continue. */
	UPROPERTY(SaveGame)
	FName LastChapterId;

	/** One per checkpoint id, sorted by order; a later visit replaces the entry. */
	UPROPERTY(SaveGame)
	TArray<FKochSavedChapter> Chapters;

	const FKochSavedChapter* FindChapter(FName CheckpointId) const;
	FKochSavedChapter& FindOrAddChapter(FName CheckpointId, int32 Order);
};
