// Rolling credits: the team by role and the third-party software and content the game uses. Opened from the main menu
// and after the prologue's end card. Scrolls with NativeTick (works while the game is paused); any key after a moment
// or the end of the roll closes it (OnFinished). Built in C++. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochCreditsWidget.generated.h"

class UVerticalBox;

DECLARE_MULTICAST_DELEGATE(FKochCreditsFinished);

UCLASS()
class KOCHSIMULATOR_API UKochCreditsWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Broadcast once (skip or end of the roll); the owner removes the widget. */
	FKochCreditsFinished OnFinished;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	void AddHeading(const FText& Text);
	void AddEntry(const FText& Role, const FText& Name);
	void AddGap(float Height);
	void Finish();

	UPROPERTY()
	TObjectPtr<UVerticalBox> Roll;

	float Elapsed = 0.0f;
	bool bFinished = false;
};
