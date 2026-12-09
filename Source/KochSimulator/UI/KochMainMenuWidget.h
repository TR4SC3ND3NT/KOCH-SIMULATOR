// Main menu (L_MainMenu): KOCH wordmark over a slow-drifting campus still, Play / Settings / Credits / Quit, a loading plate.
// Built in C++; created by AKochMenuPlayerController. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochMainMenuWidget.generated.h"

class UImage;
class UBorder;
class UVerticalBox;
class UKochSettingsWidget;

UCLASS()
class KOCHSIMULATOR_API UKochMainMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Keyboard / gamepad focus on Play. */
	void FocusDefault();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void HandlePlay();
	void HandleSettings();
	void HandleQuit();
	void HandleCredits();
	void HandleCreditsClosed();
	void HandleSettingsClosed();
	void OpenPrologue();

	UPROPERTY()
	TObjectPtr<UImage> Backdrop;

	UPROPERTY()
	TObjectPtr<UVerticalBox> Buttons;

	UPROPERTY()
	TObjectPtr<UBorder> LoadingPlate;

	UPROPERTY()
	TObjectPtr<UKochSettingsWidget> Settings;

	UPROPERTY()
	TObjectPtr<class UKochCreditsWidget> Credits;

	UPROPERTY()
	TObjectPtr<class UKochMenuButton> FirstButton;

	/** Seconds since the menu opened; drives the backdrop drift. */
	float DriftTime = 0.0f;
	FTimerHandle OpenTimer;
};
