// Tiny HUD hint under the crosshair: "[F] Finish" / "[F] Takedown" when the melee key would kill the man in front.
// Plain Slate inside a UUserWidget, so it needs no Blueprint. Shown by UKochQuickMeleeComponent. (UI owner may restyle it.)

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochFinishPromptWidget.generated.h"

class STextBlock;

UCLASS()
class KOCHSIMULATOR_API UKochFinishPromptWidget : public UUserWidget
{
	GENERATED_BODY()

public:

	/** Shows Text (empty: hidden). Cheap when unchanged. */
	void SetPrompt(const FText& Text);

protected:

	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

private:

	TSharedPtr<STextBlock> Label;
	FText Current;
};
