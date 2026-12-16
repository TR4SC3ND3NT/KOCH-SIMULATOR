// The banner when a boss falls: his name and "PUT DOWN" across a dark band, slowly spreading letters, gone after a few
// seconds. Created by AKochEncounter; removes itself. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochVictoryWidget.generated.h"

class UBorder;
class UTextBlock;

UCLASS()
class KOCHSIMULATOR_API UKochVictoryWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void Show(const FText& BossName);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UBorder> Band;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Name;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Line;

	double StartTime = 0.0;   // real time: the game runs in slow motion meanwhile
};
