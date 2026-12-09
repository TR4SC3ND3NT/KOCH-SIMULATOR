// Menu button for the main/pause/settings menus: a left amber bar and a label that light up on hover. Built in C++.
// Owners bind OnClickedNative. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochMenuButton.generated.h"

class UButton;
class UBorder;
class UTextBlock;

DECLARE_MULTICAST_DELEGATE(FKochMenuButtonClicked);

UCLASS()
class KOCHSIMULATOR_API UKochMenuButton : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Label and size; call once after creating. */
	void Setup(const FText& InLabel, int32 FontSize);

	FKochMenuButtonClicked OnClickedNative;

	/** Keyboard/gamepad focus target. */
	UButton* GetButton() const { return Button; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent) override;
	virtual void NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent) override;

private:
	UFUNCTION()
	void HandleClicked();

	UFUNCTION()
	void HandleHovered();

	UFUNCTION()
	void HandleUnhovered();

	void SetLit(bool bLit);

	bool bHovered = false;
	bool bFocused = false;

	UPROPERTY()
	TObjectPtr<UButton> Button;

	UPROPERTY()
	TObjectPtr<UBorder> Bar;

	UPROPERTY()
	TObjectPtr<UTextBlock> Label;
};
