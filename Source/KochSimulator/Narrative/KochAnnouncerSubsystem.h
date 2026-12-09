// KOCH PA announcements and security radio chatter on the prologue map, as subtitled Ink knots with chime/squelch
// sounds: the alert level (UKochAlertSubsystem) and story events pick a knot, ambient PA lines fill calm stretches.
// Knots (Narrative/Ink/Prologue.ink): radio_suspicious, pa_alarm, radio_alarm, radio_search, pa_all_clear,
// radio_gate_check, pa_ambient. Missing knots are skipped. Plays through UKochStoryFlowSubsystem's dialogue. Owner: R4 story.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AI/KochAlertSubsystem.h"
#include "KochAnnouncerSubsystem.generated.h"

UCLASS()
class KOCHSIMULATOR_API UKochAnnouncerSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	UFUNCTION()
	void HandleAlert(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel);

	UFUNCTION()
	void HandleStoryEvent(FName EventName);

	/** Plays Knot unless it played less than KnotCooldown s ago; bInterrupt false waits for silence. */
	bool Play(const FString& Knot, bool bInterrupt);

	void PlayDelayed(const FString& Knot, float Seconds);
	void PlayPending();
	void ScheduleAmbient();
	void PlayAmbient();

	TMap<FString, double> LastPlayed;
	EKochAlertLevel Alert = EKochAlertLevel::Calm;
	FString PendingKnot;
	FTimerHandle PendingTimer;
	FTimerHandle AmbientTimer;
	bool bActive = false;
};
