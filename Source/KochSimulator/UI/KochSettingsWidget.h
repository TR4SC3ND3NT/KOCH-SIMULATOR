// Settings screen shared by the main menu and the pause menu: display, controls, audio and interface options.
// Every change applies at once (UGameUserSettings / UKochGameUserSettings) and is saved when the screen closes.
// Esc or Back closes it (OnClosed). Built in C++. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochSettingsWidget.generated.h"

class UKochSettingRow;
class UVerticalBox;
class UKochMenuButton;

DECLARE_MULTICAST_DELEGATE(FKochSettingsClosed);

UCLASS()
class KOCHSIMULATOR_API UKochSettingsWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	FKochSettingsClosed OnClosed;

	/** Saves and broadcasts OnClosed (the owner removes the widget). */
	void Close();

	/** Keyboard / gamepad focus on the first option (call after adding to the screen). */
	void FocusFirst();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void AddSection(const FText& Title);
	UKochSettingRow* AddRow();

	/** Fills the resolution row for the current window mode. */
	void RefreshResolutions();

	/** Re-reads every row from the settings (after Reset). */
	void RefreshAll();

	void ApplyResolution();

	/** Display change confirmation: keep, or revert to the last confirmed mode (also on timeout). */
	void KeepDisplay();
	void RevertDisplay();
	void ApplyKoch();
	void ResetToDefaults();

	UPROPERTY()
	TObjectPtr<UVerticalBox> List;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> QualityRow;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> WindowRow;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> ResolutionRow;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> VSyncRow;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> FrameCapRow;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> UpscalerRow;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> RenderScaleRow;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> FovRow;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> SensitivityRow;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> InvertRow;

	UPROPERTY()
	TArray<TObjectPtr<UKochSettingRow>> VolumeRows;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> SubtitlesRow;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> SubtitleSizeRow;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> BrightnessRow;

	UPROPERTY()
	TObjectPtr<UKochSettingRow> MotionBlurRow;

	/** "Keep these display settings?" bar with a countdown */
	UPROPERTY()
	TObjectPtr<UWidget> ConfirmBar;

	UPROPERTY()
	TObjectPtr<class UTextBlock> ConfirmText;

	/** s left before the display change reverts; < 0 when nothing waits */
	float ConfirmLeft = -1.0f;

	TArray<FIntPoint> Resolutions;
	bool bClosed = false;
};
