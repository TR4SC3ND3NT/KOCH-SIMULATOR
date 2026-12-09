// See KochFinishPromptWidget.h.

#include "Combat/KochFinishPromptWidget.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<SWidget> UKochFinishPromptWidget::RebuildWidget()
{
	// centred, a little below the crosshair; small, white, soft shadow: a hint, not a button
	return SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.Padding(FMargin(0.0f, 150.0f, 0.0f, 0.0f))
		[
			SAssignNew(Label, STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
			.ColorAndOpacity(FLinearColor(0.95f, 0.93f, 0.9f, 0.85f))
			.ShadowOffset(FVector2D(1.0, 1.0))
			.ShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.7f))
			.Text(Current)
		];
}

void UKochFinishPromptWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Label.Reset();
}

void UKochFinishPromptWidget::SetPrompt(const FText& Text)
{
	if (Text.EqualTo(Current))
	{
		return;
	}
	Current = Text;
	if (Label.IsValid())
	{
		Label->SetText(Current);
	}
	SetVisibility(Current.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}
