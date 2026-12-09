// Playtest log: one CSV per play session in Saved/Playtest/ (koch.PlaytestLog, on by default outside Shipping).
// Rows: session start/end, story events with the time since the previous beat, objective and alert changes, deaths
// (location, cause), spots where the player stood still for 20 s+, pause/resume, and a time-per-beat summary.
// Written on events (a 1 s timer checks idling, no Tick). Feeds the checkpoint playtest notes. Owner: R4 story.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AI/KochAlertSubsystem.h"
#include "KochPlaytestLog.generated.h"

struct FKochKillInfo;

UCLASS()
class KOCHSIMULATOR_API UKochPlaytestLog : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Null outside game/PIE worlds. */
	static UKochPlaytestLog* Get(const UObject* WorldContextObject);

	/** Adds a row (no-op when logging is off). Location: the player's when null. */
	void LogEvent(const FString& Event, const FString& Detail = FString(), const FVector* Location = nullptr);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	UFUNCTION()
	void HandleStoryEvent(FName EventName);

	UFUNCTION()
	void HandleObjective(const FText& Objective);

	UFUNCTION()
	void HandleAlert(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel);

	UFUNCTION()
	void HandleKill(const FKochKillInfo& Kill);

	void CheckIdle();
	bool GetPlayerLocation(FVector& OutLocation) const;
	double SessionSeconds() const;
	void WriteRow(const FString& Event, const FString& Detail, const FVector* Location, double BeatSeconds);

	TUniquePtr<FArchive> File;
	double SessionStart = 0.0;
	double BeatStart = 0.0;
	FName CurrentBeat;
	TArray<TPair<FName, double>> BeatTimes;

	FString Objective;
	FString AlertName;
	FString LastDeathCause;
	double LastDeathRow = -100.0;

	FVector IdleAnchor = FVector::ZeroVector;
	double IdleSince = 0.0;
	bool bIdleLogged = false;
	bool bHasAnchor = false;
	FTimerHandle IdleTimer;
};
