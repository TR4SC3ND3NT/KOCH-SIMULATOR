// Overlay of an in-game cutscene (UKochCinematicSubsystem): letterbox bars that slide in, a place caption, subtitle
// lines timed to the sequence, and "hold to skip" with a progress bar. Follows the sequence player's own clock, so a
// hitch never desyncs the subtitles. Keys reach it through UI-only input focus. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Narrative/KochCinematicData.h"
#include "KochCinematicWidget.generated.h"

class UMovieSceneSequencePlayer;
class UTextBlock;
class UWidget;

DECLARE_MULTICAST_DELEGATE(FKochCinematicSkip);

UCLASS()
class KOCHSIMULATOR_API UKochCinematicWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Call before adding it to the screen. */
	void Setup(const UKochCinematicData& Data, UMovieSceneSequencePlayer* InPlayer);

	/** Skip held long enough (once). */
	FKochCinematicSkip OnSkip;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnKeyUp(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnFocusLost(const FFocusEvent& InFocusEvent) override;

private:
	void ShowLine(int32 Index);

	UPROPERTY()
	TObjectPtr<UWidget> TopBar;

	UPROPERTY()
	TObjectPtr<UWidget> BottomBar;

	UPROPERTY()
	TObjectPtr<UTextBlock> CaptionText;

	UPROPERTY()
	TObjectPtr<UTextBlock> SpeakerText;

	UPROPERTY()
	TObjectPtr<UTextBlock> LineText;

	UPROPERTY()
	TObjectPtr<UWidget> SubtitleBox;

	UPROPERTY()
	TObjectPtr<UWidget> SkipBox;

	UPROPERTY()
	TObjectPtr<UWidget> SkipFill;

	UPROPERTY()
	TObjectPtr<UWidget> FadeFromBlack;

	TWeakObjectPtr<UMovieSceneSequencePlayer> Player;
	TArray<FKochCinematicLine> Lines;
	float CaptionTime = 0.0f;
	float CaptionDuration = 0.0f;
	float FadeInSeconds = 0.0f;
	float SceneLength = 1.0f;
	float Elapsed = 0.0f;         // real time since it showed (bars, fades, skip hint)
	float SkipHeld = 0.0f;        // s the skip input is held
	int32 ShownLine = INDEX_NONE;
	int32 HeldInputs = 0;         // keys and buttons down (any of them holds the skip)
	bool bSkippable = true;
	bool bLetterbox = true;
	bool bSkipped = false;
};
