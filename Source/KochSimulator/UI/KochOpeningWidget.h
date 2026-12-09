// Overlay of the opening scene (LS_Opening): letterbox bars, a place caption, the phone message that sets the story
// off, and a skip hint. Times itself with NativeTick (the sequence plays in game time; the overlay only follows it).
// Any key after a second asks to skip (OnSkip). Created by AShooterPlayerController. All story text is TODO_LORE. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochOpeningWidget.generated.h"

class UWidget;
class UTextBlock;

DECLARE_MULTICAST_DELEGATE(FKochOpeningSkip);

UCLASS()
class KOCHSIMULATOR_API UKochOpeningWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** The player asked to skip (once). */
	FKochOpeningSkip OnSkip;

	/** Fades the overlay out over the last second of the scene. */
	void SetSceneLength(float Seconds) { SceneLength = Seconds; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	void RequestSkip();

	UPROPERTY()
	TObjectPtr<UWidget> Caption;

	UPROPERTY()
	TObjectPtr<UWidget> Phone;

	UPROPERTY()
	TObjectPtr<UWidget> SkipHint;

	UPROPERTY()
	TObjectPtr<UWidget> FadeFromBlack;

	float Elapsed = 0.0f;
	float SceneLength = 14.0f;
	bool bSkipped = false;
};
