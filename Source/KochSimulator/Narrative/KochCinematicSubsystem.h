// In-game cutscenes: plays the UKochCinematicData whose TriggerEvent fires (or one a gameplay actor asks for), with the
// letterbox/subtitle overlay, hold-to-skip, the player hidden, shielded and moved to the scene's mark, and back into play
// at the end. Enemies treat the player as shielded meanwhile (UKochPopulationSubsystem::IsPlayerShielded). The boss arena
// waits for its intro; the story flow holds the end card until the outro ends. koch.Cinematics 0 turns them off. Owner: R4.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochCinematicSubsystem.generated.h"

class ALevelSequenceActor;
class UAudioComponent;
class APawn;
class ULevelSequencePlayer;
class UKochCinematicData;
class UKochCinematicWidget;

/** bPlaying, and the trigger event of the cutscene that started or ended. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FKochCinematicStateChanged, bool /*bPlaying*/, FName /*TriggerEvent*/);

UCLASS()
class KOCHSIMULATOR_API UKochCinematicSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Null outside game/PIE worlds. */
	static UKochCinematicSubsystem* Get(const UObject* WorldContextObject);

	/** True while a cutscene plays in WorldContextObject's world. */
	static bool IsCinematicPlaying(const UObject* WorldContextObject);

	/** A cutscene exists for Event and would play now (cvar on, not yet seen this run). */
	bool WouldPlayFor(FName Event) const;

	/** Plays the cutscene for Event; OnDone runs when it ends or is skipped. False (OnDone not called) = none played. */
	bool PlayForEvent(FName Event, FSimpleDelegate OnDone = FSimpleDelegate());

	bool IsPlaying() const { return Active != nullptr; }

	/** Trigger event of the cutscene playing now (None when none). */
	FName GetActiveTrigger() const;

	/** The cutscene for Event started in this world (playing or done). */
	bool WasPlayed(FName Event) const { return Played.Contains(Event); }

	/** Ends the current cutscene as if skipped (the end state is restored, its finished event fires). */
	void Skip();

	FKochCinematicStateChanged OnStateChanged;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	UFUNCTION()
	void HandleStoryEvent(FName EventName);

	UFUNCTION()
	void HandleSequenceFinished();

	void IndexCinematics();
	void Finish(bool bSkipped);
	void MovePlayerToMark(APawn& Pawn, FName MarkTag) const;

	/** Trigger event -> data asset (loaded only when it plays). */
	TMap<FName, FSoftObjectPath> ByEvent;

	/** Cutscenes played in this world (bOncePerRun). */
	TSet<FName> Played;

	UPROPERTY(Transient)
	TObjectPtr<UKochCinematicData> Active;

	UPROPERTY(Transient)
	TObjectPtr<ULevelSequencePlayer> SequencePlayer;

	UPROPERTY(Transient)
	TObjectPtr<ALevelSequenceActor> SequenceActor;

	UPROPERTY(Transient)
	TObjectPtr<UKochCinematicWidget> Widget;

	/** Real actors bound into the playing scene (their AI paused, bodies on the sequence's clips). */
	void TakeOver(const TArray<AActor*>& Actors);
	void Release(bool bKill);

	void ScheduleSounds(const UKochCinematicData& Data);

	TArray<FTimerHandle> SoundTimers;

	/** Still sounding when the scene ends or is skipped: faded out. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> PlayingSounds;

	TArray<TWeakObjectPtr<AActor>> TakenOver;

	FSimpleDelegate PendingDone;
	TWeakObjectPtr<APawn> ShieldedPawn;
	bool bPawnCouldBeDamaged = true;
	bool bFinishing = false;
};
