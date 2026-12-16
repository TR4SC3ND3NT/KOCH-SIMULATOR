// Save, Continue and Chapters. Reaching a respawn checkpoint autosaves (async) a chapter: the run state plus a JPEG of
// the game view without UI. Continue / a chapter reopens the prologue map and restores it: checkpoints up to it count
// as reached, the player starts there (frozen behind a black fade until World Partition has streamed the ground in),
// the objective, the gate (won), difficulty and guns come back. The menu and the loading screen read the thumbnails.
// Health, throwables, dead guards and the alert level are not restored (a restore is a fresh respawn there).
// koch.SaveDisabled 1 turns autosave off; koch.SaveClear deletes the file. Owner: R2 (game shell).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Save/KochSaveGame.h"
#include "KochSaveSubsystem.generated.h"

class AKochCheckpoint;
class UTexture2D;
class UWorld;
struct FActorsInitializedParams;

UCLASS()
class KOCHSIMULATOR_API UKochSaveSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UKochSaveSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Fired in the current run, including events restored from the save (Player.Died is never recorded). */
	bool HasFiredEvent(FName EventName) const { return FiredEvents.Contains(EventName); }

	/** A run can be continued. */
	bool HasSave() const;

	/** Loads the last chapter (no-op without a save). */
	void ContinueGame();

	/** Loads a reached chapter by checkpoint id. */
	void StartChapter(FName CheckpointId);

	/** A fresh run from the street: clears the run state (the file and its chapters stay) and opens the prologue map. */
	void NewGame();

	/** Between ContinueGame/StartChapter and the end of the restore (the story flow skips its intro meanwhile). */
	bool IsRestoring() const { return Pending.IsSet(); }

	/** After a load was applied in the game world (the player can move again). */
	FSimpleMulticastDelegate OnRestored;

	/** Chapters for the menu, in route order. */
	const TArray<FKochSavedChapter>& GetChapters() const;

	/** The chapter Continue loads, or null. */
	const FKochSavedChapter* GetLastChapter() const;

	/** Decoded thumbnail of a chapter (cached); its location still when it has none and on Mac. */
	UTexture2D* GetChapterImage(FName CheckpointId);

	/** For the loading screen while a Continue / chapter loads: its thumbnail and caption; null / empty otherwise. */
	UTexture2D* GetPendingLoadImage() const { return PendingLoadImage; }
	FText GetPendingLoadCaption() const { return PendingLoadCaption; }

	/** Deletes the save file and forgets the chapters (koch.SaveClear). */
	void ClearSave();

private:
	/** The restore target, kept from the menu until the game world has applied it. */
	struct FPendingRestore
	{
		FKochSavedRun Run;
		bool bAppliedCheckpoints = false;
	};

	void OpenRun(const FKochSavedChapter& Chapter);

	// recording
	void HandleWorldInitializedActors(const FActorsInitializedParams& Params);
	void HandleWorldBeginTearDown(UWorld* World);
	void BindWorld(UWorld& World);
	UFUNCTION()
	void HandleStoryEvent(FName EventName);
	void HandleCheckpointReached(AKochCheckpoint* Checkpoint);
	void CaptureRunState(const AKochCheckpoint& Checkpoint, FKochSavedRun& OutRun) const;
	void RequestThumbnail();
	void HandleScreenshot(int32 Width, int32 Height, const TArray<FColor>& Colors);
	void FinishPendingSave();
	void WriteSave();

	// restoring
	void ApplyCheckpoints(UWorld& World);
	void HandleRestoredWorldBeginPlay();
	void PollStreaming();
	void FinishRestore();
	void RestoreWeapons(APawn& Pawn, const FKochSavedRun& Run) const;

	UPROPERTY(Transient)
	TObjectPtr<UKochSaveGame> Save;

	/** Decoded thumbnails by checkpoint id. */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UTexture2D>> ImageCache;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> PendingLoadImage;

	FText PendingLoadCaption;

	TOptional<FPendingRestore> Pending;

	/** Story events of the current run. */
	TSet<FName> FiredEvents;

	/** Play time banked before the current world started (s) and that world's start in unpaused time. */
	float BankedPlaytime = 0.0f;
	double WorldStartTime = 0.0;

	/** Chapter waiting for its thumbnail before the file is written. */
	TOptional<FKochSavedChapter> PendingSave;
	bool bScreenshotBound = false;
	FDelegateHandle ScreenshotHandle;
	FTimerHandle ThumbnailTimeout;

	TWeakObjectPtr<UWorld> GameWorld;
	FDelegateHandle InitActorsHandle;
	FDelegateHandle TearDownHandle;
	FDelegateHandle WorldBeginPlayHandle;
	FDelegateHandle CheckpointHandle;
	FTimerHandle StreamingTimer;
	double RestoreStartTime = 0.0;
};
