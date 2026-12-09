// In-game HUD: alert meter (top left), objective (top centre), subtitles (bottom centre), health (bottom
// left), ammo (bottom right) and the death screen. Listens to UKochNarrativeSubsystem and UKochAlertSubsystem; the
// player controller feeds health/ammo/death. Event driven (timers only while something fades). Built in C++.
// The interaction prompt and kill feed stay separate widgets. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "AI/KochAlertSubsystem.h"
#include "KochHUDWidget.generated.h"

class UBorder;
class UProgressBar;
class UTextBlock;
class UWidget;

UCLASS()
class KOCHSIMULATOR_API UKochHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** 0..1 of max health; a drop flashes the bar. */
	void SetHealth(float LifePercent);

	/** MagazineSize 0 hides the counter (no weapon drawn). */
	void SetAmmo(int32 MagazineSize, int32 Bullets);

	/** Fades in the death screen; Cause may be empty. */
	void ShowDeath(const FText& Cause);
	void HideDeath();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	UFUNCTION()
	void HandleObjective(const FText& Objective);

	UFUNCTION()
	void HandleSubtitle(const FText& Speaker, const FText& Line, float Seconds);

	UFUNCTION()
	void HandleAlert(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel);

	void HideSubtitle();
	void ShowAlert(EKochAlertLevel Level);
	void BlinkAlarm();

	/** Fades a widget's render opacity over Seconds (game time). */
	void Fade(UWidget* Widget, float From, float To, float Seconds);
	void StepFades();

	UPROPERTY()
	TObjectPtr<UWidget> ObjectiveBlock;

	UPROPERTY()
	TObjectPtr<UTextBlock> ObjectiveText;

	UPROPERTY()
	TObjectPtr<UWidget> AlertBlock;

	UPROPERTY()
	TObjectPtr<UTextBlock> AlertText;

	UPROPERTY()
	TArray<TObjectPtr<UBorder>> AlertSegments;

	UPROPERTY()
	TObjectPtr<UBorder> SubtitlePlate;

	UPROPERTY()
	TObjectPtr<UTextBlock> SubtitleSpeaker;

	UPROPERTY()
	TObjectPtr<UTextBlock> SubtitleLine;

	UPROPERTY()
	TObjectPtr<UProgressBar> HealthBar;

	UPROPERTY()
	TObjectPtr<UWidget> AmmoBlock;

	UPROPERTY()
	TObjectPtr<UTextBlock> AmmoText;

	UPROPERTY()
	TObjectPtr<UTextBlock> MagazineText;

	UPROPERTY()
	TObjectPtr<UBorder> DeathPlate;

	UPROPERTY()
	TObjectPtr<UTextBlock> DeathCause;

	struct FFade
	{
		TWeakObjectPtr<UWidget> Widget;
		float From = 0.0f;
		float To = 1.0f;
		float Duration = 0.5f;
		float Elapsed = 0.0f;
	};
	TArray<FFade> Fades;

	FTimerHandle FadeTimer;
	FTimerHandle SubtitleTimer;
	FTimerHandle AlarmBlinkTimer;
	float LastHealth = 1.0f;
	bool bDeathShown = false;
};
