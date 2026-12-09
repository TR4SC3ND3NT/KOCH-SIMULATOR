// See KochInteractionWidget.h.

#include "KochInteractionWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/CoreStyle.h"

namespace
{
	const FLinearColor Amber(1.0f, 0.69f, 0.0f);     // HUD amber from the style sheet (#FFB000)
	const FLinearColor PromptPlateColor(0.0f, 0.0f, 0.0f, 0.6f);

	FSlateBrush RoundedPlate(const FLinearColor& Color, float Radius)
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.TintColor = FSlateColor(Color);
		Brush.OutlineSettings = FSlateBrushOutlineSettings(Radius);
		return Brush;
	}
}

void UKochInteractionWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	UCanvasPanelSlot* ColumnSlot = Canvas->AddChildToCanvas(Column);
	ColumnSlot->SetAnchors(FAnchors(0.5f, 0.72f));
	ColumnSlot->SetAlignment(FVector2D(0.5, 0.0));
	ColumnSlot->SetAutoSize(true);

	// speech line
	SpeechText = WidgetTree->ConstructWidget<UTextBlock>();
	SpeechText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 17));
	SpeechText->SetJustification(ETextJustify::Center);
	SpeechText->SetShadowOffset(FVector2D(1.0, 1.0));
	SpeechPlate = WidgetTree->ConstructWidget<UBorder>();
	SpeechPlate->SetBrush(RoundedPlate(PromptPlateColor, 6.0f));
	SpeechPlate->SetPadding(FMargin(16.0f, 8.0f));
	SpeechPlate->SetContent(SpeechText);
	SpeechPlate->SetVisibility(ESlateVisibility::Collapsed);
	UVerticalBoxSlot* SpeechSlot = Column->AddChildToVerticalBox(SpeechPlate);
	SpeechSlot->SetHorizontalAlignment(HAlign_Center);
	SpeechSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));

	// prompt: [E] text
	UTextBlock* Key = WidgetTree->ConstructWidget<UTextBlock>();
	Key->SetText(FText::FromString(TEXT("E")));
	Key->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 18));
	Key->SetColorAndOpacity(FSlateColor(FLinearColor::Black));
	UBorder* KeyCap = WidgetTree->ConstructWidget<UBorder>();
	KeyCap->SetBrush(RoundedPlate(Amber, 5.0f));
	KeyCap->SetPadding(FMargin(11.0f, 3.0f));
	KeyCap->SetContent(Key);

	PromptText = WidgetTree->ConstructWidget<UTextBlock>();
	PromptText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 17));
	PromptText->SetShadowOffset(FVector2D(1.0, 1.0));

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
	UHorizontalBoxSlot* KeySlot = Row->AddChildToHorizontalBox(KeyCap);
	KeySlot->SetVerticalAlignment(VAlign_Center);
	UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(PromptText);
	TextSlot->SetVerticalAlignment(VAlign_Center);
	TextSlot->SetPadding(FMargin(10.0f, 0.0f, 0.0f, 0.0f));

	PromptPlate = WidgetTree->ConstructWidget<UBorder>();
	PromptPlate->SetBrush(RoundedPlate(PromptPlateColor, 8.0f));
	PromptPlate->SetPadding(FMargin(12.0f, 7.0f));
	PromptPlate->SetContent(Row);
	PromptPlate->SetVisibility(ESlateVisibility::Collapsed);
	Column->AddChildToVerticalBox(PromptPlate)->SetHorizontalAlignment(HAlign_Center);

	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UKochInteractionWidget::SetPrompt(const FText& Text)
{
	if (!PromptPlate)
	{
		return;
	}
	PromptText->SetText(Text);
	PromptPlate->SetVisibility(Text.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void UKochInteractionWidget::ShowSpeech(const FText& Speaker, const FText& Line, float Seconds)
{
	if (!SpeechPlate)
	{
		return;
	}
	SpeechText->SetText(FText::Format(NSLOCTEXT("KochInteraction", "Speech", "{0}: {1}"), Speaker, Line));
	SpeechPlate->SetVisibility(ESlateVisibility::HitTestInvisible);
	SpeechLeft = Seconds;
}

void UKochInteractionWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (SpeechLeft > 0.0f)
	{
		SpeechLeft -= InDeltaTime;
		if (SpeechLeft <= 0.0f)
		{
			SpeechPlate->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}
