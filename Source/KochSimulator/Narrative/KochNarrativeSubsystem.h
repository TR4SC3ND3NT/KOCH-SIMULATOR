// Story beats at run time: the current objective, subtitle lines and named story events.
// Gameplay code (encounters, AI barks, triggers) calls it; the HUD and the Ink dialogue layer listen. Owner: R4 story/UI.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochNarrativeSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FKochObjectiveChanged, const FText&, Objective);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FKochSubtitleDelegate, const FText&, Speaker, const FText&, Line, float, Seconds);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FKochStoryEventDelegate, FName, EventName);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FKochBossHealthDelegate, const FText&, BossName, float, Fraction);

UCLASS()
class KOCHSIMULATOR_API UKochNarrativeSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:

	/** Null outside game/PIE worlds. */
	static UKochNarrativeSubsystem* Get(const UObject* WorldContextObject);

	/** Replaces the objective line; empty text clears it. */
	UFUNCTION(BlueprintCallable, Category="Koch|Narrative")
	void SetObjective(const FText& NewObjective);

	UFUNCTION(BlueprintPure, Category="Koch|Narrative")
	const FText& GetObjective() const { return Objective; }

	/** Seconds a line stays readable: about 15 characters per second plus a moment to find it, 2..8 s. */
	static float ReadingTime(const FText& Line);

	/** One subtitle line. Seconds <= 0 picks a reading time from the line length. */
	UFUNCTION(BlueprintCallable, Category="Koch|Narrative")
	void ShowSubtitle(const FText& Speaker, const FText& Line, float Seconds = 0.0f);

	/** A named story beat happened (e.g. "Gate.Refused", "Prologue.End"); listeners start dialogue, music or cards. */
	UFUNCTION(BlueprintCallable, Category="Koch|Narrative")
	void NotifyStoryEvent(FName EventName);

	UPROPERTY(BlueprintAssignable, Category="Koch|Narrative")
	FKochObjectiveChanged OnObjectiveChanged;

	UPROPERTY(BlueprintAssignable, Category="Koch|Narrative")
	FKochSubtitleDelegate OnSubtitle;

	UPROPERTY(BlueprintAssignable, Category="Koch|Narrative")
	FKochStoryEventDelegate OnStoryEvent;

	/** Boss fight health for the HUD bar: Fraction 0..1 shows or updates it (call on every change). Owner of the call: the boss (R3). */
	UFUNCTION(BlueprintCallable, Category="Koch|Narrative")
	void SetBossHealth(const FText& BossName, float Fraction);

	/** Fight over (boss dead, player left or died): hides the bar. */
	UFUNCTION(BlueprintCallable, Category="Koch|Narrative")
	void HideBossHealth();

	/** Fraction < 0 means hidden. */
	UPROPERTY(BlueprintAssignable, Category="Koch|Narrative")
	FKochBossHealthDelegate OnBossHealthChanged;

protected:

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:

	FText Objective;
};
