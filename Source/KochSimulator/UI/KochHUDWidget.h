// In-game HUD: alert meter (top left), objective (top centre), subtitles (bottom centre), health (bottom
// left), ammo (bottom right), the hit marker (centre, R3 kill feel) and the death screen. Listens to UKochNarrativeSubsystem and UKochAlertSubsystem; the
// player controller feeds health/ammo/death. Boss bar (top centre) from UKochNarrativeSubsystem::OnBossHealthChanged.
// Event driven (timers only while something fades). Built in C++.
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
	/** The player's round landed: a small white X around the crosshair, a bigger red one when it killed. */
	void ShowHitMarker(bool bKill);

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

	UFUNCTION()
	void HandleBossHealth(const FText& BossName, float Fraction);

	void StepBossChip();
	void HideBoss();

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

	UPROPERTY()
	TObjectPtr<UWidget> BossBlock;

	UPROPERTY()
	TObjectPtr<UTextBlock> BossNameText;

	UPROPERTY()
	TObjectPtr<UProgressBar> BossBar;

	/** Trailing white bar that drains after a hit, so the damage reads */
	UPROPERTY()
	TObjectPtr<UProgressBar> BossChipBar;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> HitMarker;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UBorder>> HitMarkerBars;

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
	FTimerHandle BossChipTimer;
	FTimerHandle BossHideTimer;
	float BossFraction = 1.0f;
	float BossChip = 1.0f;
	/** s the chip bar waits before draining */
	float BossChipHold = 0.0f;
	float LastHealth = 1.0f;
	bool bDeathShown = false;
};
