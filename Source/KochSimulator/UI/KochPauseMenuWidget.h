// Pause menu (Esc in game): the current objective as a reminder, Resume / Settings / Main Menu / Quit.
// Built in C++; AShooterPlayerController creates it, pauses the game and binds OnResume / OnMainMenu. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochPauseMenuWidget.generated.h"

class UVerticalBox;
class UTextBlock;
class UKochSettingsWidget;

DECLARE_MULTICAST_DELEGATE(FKochPauseAction);

UCLASS()
class KOCHSIMULATOR_API UKochPauseMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	FKochPauseAction OnResume;
	FKochPauseAction OnMainMenu;

	/** True while the settings screen is open on top (Esc then closes settings, not the pause menu). */
	bool IsInSettings() const { return Settings != nullptr; }

	/** Keyboard / gamepad focus on Resume. */
	void FocusDefault();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void HandleSettings();
	void HandleSettingsClosed();
	void HandleQuit();

	UPROPERTY()
	TObjectPtr<UVerticalBox> Column;

	UPROPERTY()
	TObjectPtr<UTextBlock> ObjectiveText;

	UPROPERTY()
	TObjectPtr<UKochSettingsWidget> Settings;

	UPROPERTY()
	TObjectPtr<class UKochMenuButton> FirstButton;
};
