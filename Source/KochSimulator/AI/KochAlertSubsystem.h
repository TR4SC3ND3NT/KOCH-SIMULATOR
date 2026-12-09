// KOCH site security alert: Calm -> Suspicious -> Alarm -> Search -> Calm.
// AI and encounters raise it; the HUD alert meter, music and reinforcements read it. Owner: R3 AI.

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
};
