// See KochCardWidget.h.

#include "UI/KochCardWidget.h"
#include "UI/KochUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

#define LOCTEXT_NAMESPACE "KochCard"

namespace
{
	constexpr float CardFadeIn = 0.8f;   // s
	constexpr float CardFadeOut = 0.6f;  // s
}

void UKochCardWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);

	UBorder* Root = WidgetTree->ConstructWidget<UBorder>();
	Root->SetBrush(KochUI::Brush(KochUI::Charcoal));
	Root->SetHorizontalAlignment(HAlign_Center);
	Root->SetVerticalAlignment(VAlign_Center);
	WidgetTree->RootWidget = Root;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	USizeBox* ColumnSize = WidgetTree->ConstructWidget<USizeBox>();
	ColumnSize->SetWidthOverride(920.0f);
	ColumnSize->SetContent(Column);
	Root->SetContent(ColumnSize);

	TitleText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 54, 260), KochUI::Text, false);
	Column->AddChildToVerticalBox(TitleText);

	UBorder* Rule = WidgetTree->ConstructWidget<UBorder>();
	Rule->SetBrush(KochUI::Brush(KochUI::Amber));
	USizeBox* RuleSize = WidgetTree->ConstructWidget<USizeBox>();
	RuleSize->SetWidthOverride(80.0f);
	RuleSize->SetHeightOverride(3.0f);
	RuleSize->SetContent(Rule);
	UVerticalBoxSlot* RuleSlot = Column->AddChildToVerticalBox(RuleSize);
	RuleSlot->SetHorizontalAlignment(HAlign_Left);
	RuleSlot->SetPadding(FMargin(2.0f, 10.0f, 0.0f, 22.0f));

	BodyText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("Light", 24), KochUI::Text, false);
	BodyText->SetAutoWrapText(true);
	BodyText->SetLineHeightPercentage(1.15f);
	Column->AddChildToVerticalBox(BodyText);

	UTextBlock* HintText = KochUI::MakeText(WidgetTree, LOCTEXT("Hint", "PRESS ANY KEY TO CONTINUE"), KochUI::Font("BoldCondensed", 15, 350), KochUI::TextDim, false);
	Hint = HintText;
	Hint->SetRenderOpacity(0.0f);
	Column->AddChildToVerticalBox(HintText)->SetPadding(FMargin(2.0f, 48.0f, 0.0f, 0.0f));

	SetRenderOpacity(0.0f);
}

void UKochCardWidget::Setup(const FText& Title, const FText& Body, float InMinSeconds, float InMaxSeconds)
{
	TitleText->SetText(Title);
	BodyText->SetText(Body);
	MinSeconds = FMath::Max(InMinSeconds, 0.0f);
	MaxSeconds = InMaxSeconds;
	Elapsed = 0.0f;
	FadeOut = -1.0f;
	bBroadcast = false;
}

void UKochCardWidget::Finish()
{
	if (FadeOut < 0.0f && Elapsed >= MinSeconds)
	{
		FadeOut = 0.0f;
	}
}

void UKochCardWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// Slate delta is real time, so the card keeps counting while the game is paused
	Elapsed += InDeltaTime;

	if (FadeOut >= 0.0f)
	{
		FadeOut += InDeltaTime;
		SetRenderOpacity(1.0f - FMath::Clamp(FadeOut / CardFadeOut, 0.0f, 1.0f));
		if (FadeOut >= CardFadeOut && !bBroadcast)
		{
			bBroadcast = true;
			OnFinished.Broadcast();
		}
		return;
	}

	SetRenderOpacity(FMath::Clamp(Elapsed / CardFadeIn, 0.0f, 1.0f));
	Hint->SetRenderOpacity(FMath::Clamp((Elapsed - MinSeconds) / 0.5f, 0.0f, 1.0f));
	if (MaxSeconds > 0.0f && Elapsed >= MaxSeconds)
	{
		Finish();
	}
}

FReply UKochCardWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (!InKeyEvent.IsRepeat())
	{
		Finish();
	}
	return FReply::Handled();
}

FReply UKochCardWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Finish();
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
