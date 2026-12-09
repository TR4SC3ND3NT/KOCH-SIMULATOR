// KOCH site security alert: Calm -> Suspicious -> Alarm -> Search -> Calm.
// AI and encounters raise it; UKochPopulationSubsystem cools it down; the HUD alert meter, music and reinforcements
// read it. Entering Alarm fires the story event "Alarm.Raised" (PA line). Owner: R3 AI.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochAlertSubsystem.generated.h"

UENUM(BlueprintType)
enum class EKochAlertLevel : uint8
{
	Calm,
	/** Something odd (a noise, a glimpse): nearby guards investigate. */
	Suspicious,
	/** Hostile confirmed (shots, a body, a fight): squads engage, reinforcements come. */
	Alarm,
	/** Lost the player after an alarm: squads sweep the last known area, then calm down. */
	Search
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FKochAlertChanged, EKochAlertLevel, NewLevel, EKochAlertLevel, OldLevel);

UCLASS()
class KOCHSIMULATOR_API UKochAlertSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:

	/** Null outside game/PIE worlds. */
	static UKochAlertSubsystem* Get(const UObject* WorldContextObject);

	/** Raises the level (never lowers it) and remembers where it came from. Search counts as below Alarm. */
	UFUNCTION(BlueprintCallable, Category="Koch|Alert")
	void RaiseAlert(EKochAlertLevel Level, FVector Location, AActor* Source);

	/** Sets the level directly (scripted beats, cool-down). */
	UFUNCTION(BlueprintCallable, Category="Koch|Alert")
	void SetAlertLevel(EKochAlertLevel Level);

	/** A guard is in contact with the player (sees or hunts him): keeps an Alarm from cooling down. */
	void ReportContact(const FVector& Location);

	/** Game time (s) of the last raise or contact report. */
	double GetLastActivityTime() const { return LastActivityTime; }

	/** Game time (s) when the current level was entered. */
	double GetLevelStartTime() const { return LevelStartTime; }

	UFUNCTION(BlueprintPure, Category="Koch|Alert")
	EKochAlertLevel GetAlertLevel() const { return Level; }

	/** World location of the last raise (cm). */
	UFUNCTION(BlueprintPure, Category="Koch|Alert")
	FVector GetLastAlertLocation() const { return LastLocation; }

	UPROPERTY(BlueprintAssignable, Category="Koch|Alert")
	FKochAlertChanged OnAlertChanged;

protected:

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:

	EKochAlertLevel Level = EKochAlertLevel::Calm;
	FVector LastLocation = FVector::ZeroVector;
	double LastActivityTime = 0.0;
	double LevelStartTime = 0.0;
	/** Last "Alarm.Raised" event, so a flickering alarm does not repeat the PA line. */
	double LastAlarmEventTime = -1.0e9;
};
