// Full-screen story card (intro, prologue end): title, amber rule, body text, "press any key" hint. Fades in and out
// and times itself with NativeTick because cards show while the game is paused (world timers stop). Any key or click
// after MinSeconds closes it; MaxSeconds > 0 closes it on its own. Created by AShooterPlayerController. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochCardWidget.generated.h"

class UTextBlock;
class UWidget;

DECLARE_MULTICAST_DELEGATE(FKochCardFinished);

UCLASS()
class KOCHSIMULATOR_API UKochCardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void Setup(const FText& Title, const FText& Body, float InMinSeconds, float InMaxSeconds);

	/** Starts the fade-out (ignored before MinSeconds). */
	void Finish();

	/** Broadcast once the fade-out has ended; the owner removes the widget. */
	FKochCardFinished OnFinished;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	UPROPERTY()
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY()
	TObjectPtr<UTextBlock> BodyText;

	UPROPERTY()
	TObjectPtr<UWidget> Hint;

	float MinSeconds = 1.5f;
	float MaxSeconds = 0.0f;
	float Elapsed = 0.0f;
	/** < 0 while showing; seconds into the fade-out once finishing. */
	float FadeOut = -1.0f;
	bool bBroadcast = false;
};
