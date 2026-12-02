// HUD interaction prompt: a key cap and a line ("E  Talk to Guard") low in the centre, and a short speech line above it.
// Built in C++ like the kill feed. Driven by UKochInteractionSubsystem.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochInteractionWidget.generated.h"

class UBorder;
class UTextBlock;

UCLASS()
class KOCHSIMULATOR_API UKochInteractionWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Empty text hides the prompt. */
	void SetPrompt(const FText& Text);

	/** Shows a speech line above the prompt for Seconds. */
	void ShowSpeech(const FText& Speaker, const FText& Line, float Seconds);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	UPROPERTY()
	TObjectPtr<UBorder> PromptPlate;

	UPROPERTY()
	TObjectPtr<UTextBlock> PromptText;

	UPROPERTY()
	TObjectPtr<UBorder> SpeechPlate;

	UPROPERTY()
	TObjectPtr<UTextBlock> SpeechText;

	float SpeechLeft = 0.0f;
};
