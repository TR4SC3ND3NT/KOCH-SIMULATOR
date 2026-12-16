// Main menu (L_MainMenu): KOCH wordmark over a slow-drifting campus still, Continue (with the last checkpoint's
// screenshot) / New Game / Chapters / Settings / Credits / Quit, a loading plate. Continue and Chapters show only with a
// save (UKochSaveSubsystem). Built in C++; created by AKochMenuPlayerController. Owner: R4 UI.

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

	/** -showcase: scripted menu tour for the run video (development builds). */
	void TickShowcase(float DeltaSeconds);
	float ShowcaseTime = 0.0f;
	void OpenPrologue();
	void HandleContinue();
	void HandleChapters();
	void HandleChaptersClosed();
	void HandleChapterChosen(FName CheckpointId);

	/** Shows the loading plate and runs Load one frame later (so the plate is on screen before the blocking load). */
	void StartLoading(TFunction<void()> Load);

	/** Card beside the buttons: last checkpoint's screenshot, place and date. */
	void BuildContinueCard(class UCanvasPanel* Canvas);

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

	UPROPERTY()
	TObjectPtr<class UKochChaptersWidget> Chapters;

	UPROPERTY()
	TObjectPtr<UVerticalBox> ContinueCard;

	/** What the load timer runs (new game, continue or a chapter). */
	TFunction<void()> PendingLoad;

	/** Seconds since the menu opened; drives the backdrop drift. */
	float DriftTime = 0.0f;
	FTimerHandle OpenTimer;
};
