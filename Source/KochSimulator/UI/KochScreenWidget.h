// Content of a KOCH in-world screen (AKochInfoScreen): letterhead, a cycling notice and a security status bar that
// turns red on alarm. 1600 x 900 layout, rendered by a manually redrawn widget component. Built in C++. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "AI/KochAlertSubsystem.h"
#include "KochScreenWidget.generated.h"

class UBorder;
class UTextBlock;

UCLASS()
class KOCHSIMULATOR_API UKochScreenWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetDepartment(const FText& Department);
	void SetNotice(const FText& Kicker, const FText& Message);
	void SetAlert(EKochAlertLevel Level);

	/** Alarm blink phase (dims the status bar). */
	void SetBlinkOn(bool bOn);

protected:
	virtual void NativeOnInitialized() override;

private:
	UPROPERTY()
	TObjectPtr<UTextBlock> DepartmentText;

	UPROPERTY()
	TObjectPtr<UTextBlock> KickerText;

	UPROPERTY()
	TObjectPtr<UTextBlock> MessageText;

	UPROPERTY()
	TObjectPtr<UBorder> StatusBar;

	UPROPERTY()
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY()
	TObjectPtr<UBorder> Background;
};
