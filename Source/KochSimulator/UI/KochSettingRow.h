// One line of the settings menu: a label and either "< value >" (a list of choices) or a slider with its value.
// Built in C++; the settings widget passes a callback per row. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochSettingRow.generated.h"

class UButton;
class USlider;
class UTextBlock;
class UHorizontalBox;

UCLASS()
class KOCHSIMULATOR_API UKochSettingRow : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Arrows cycle through Options (wrapping); OnChanged gets the new index. */
	void InitChoice(const FText& Label, TArray<FText> InOptions, int32 Index, TFunction<void(int32)> OnChanged);

	/** Slider from Min to Max in Step; Format turns the value into its label. */
	void InitSlider(const FText& Label, float Min, float Max, float StepSize, float Value, TFunction<FText(float)> InFormat, TFunction<void(float)> OnChanged);

	/** Sets the shown value without calling back (e.g. after Reset). */
	void SetIndex(int32 Index);
	void SetSliderValue(float Value);

	/** Replaces the choices (e.g. resolutions after a window-mode change). */
	void SetOptions(TArray<FText> InOptions, int32 Index);

	/** Gives keyboard / gamepad focus to the value control. */
	void FocusValue();

protected:
	virtual void NativeOnInitialized() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent) override;
	virtual void NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent) override;

private:
	UButton* MakeArrow(const FText& Glyph);

	UFUNCTION()
	void HandlePrev();

	UFUNCTION()
	void HandleNext();

	UFUNCTION()
	void HandleSlider(float Value);

	void Step(int32 Delta);

	UPROPERTY()
	TObjectPtr<class UBorder> RowPlate;

	UPROPERTY()
	TObjectPtr<UTextBlock> LabelText;

	UPROPERTY()
	TObjectPtr<UTextBlock> ValueText;

	UPROPERTY()
	TObjectPtr<UHorizontalBox> ValueBox;

	UPROPERTY()
	TObjectPtr<UButton> PrevButton;

	UPROPERTY()
	TObjectPtr<UButton> NextButton;

	UPROPERTY()
	TObjectPtr<USlider> Slider;

	TArray<FText> Options;
	int32 CurrentIndex = 0;
	TFunction<void(int32)> OnChoice;
	TFunction<void(float)> OnSlider;
	TFunction<FText(float)> Format;
	float SliderStep = 1.0f;
};
