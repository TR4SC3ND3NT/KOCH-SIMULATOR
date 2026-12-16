// See KochOpeningWidget.h.

#include "UI/KochOpeningWidget.h"
#include "UI/KochUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

#define LOCTEXT_NAMESPACE "KochOpening"

namespace
{
	// seconds into the scene (LS_Opening is 14 s; see Scripts/Unreal/story/make_opening_sequence.py)
	constexpr float OpeningCaptionIn = 1.5f;
	constexpr float OpeningCaptionOut = 5.5f;
	constexpr float OpeningPhoneIn = 6.0f;
	constexpr float OpeningPhoneOut = 11.8f;
	constexpr float OpeningSlide = 0.6f;          // s of a phone slide
	constexpr float OpeningPhoneTravel = 760.0f;  // slate units below the screen when hidden
	constexpr float OpeningBarHeight = 0.11f;     // letterbox bar, fraction of the screen height
	constexpr float OpeningSkipAfter = 1.0f;

	float OpeningWindow(float T, float In, float Out, float Fade)
	{
		return FMath::Clamp((T - In) / Fade, 0.0f, 1.0f) * FMath::Clamp((Out - T) / Fade, 0.0f, 1.0f);
	}
}

void UKochOpeningWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);

	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;

	auto AddFill = [this, Canvas](const FLinearColor& Color, const FAnchors& Anchors) -> UBorder*
	{
		UBorder* Fill = WidgetTree->ConstructWidget<UBorder>();
		Fill->SetBrush(KochUI::Brush(Color));
		UCanvasPanelSlot* FillSlot = Canvas->AddChildToCanvas(Fill);
		FillSlot->SetAnchors(Anchors);
		FillSlot->SetOffsets(FMargin(0.0f));
		return Fill;
	};
	AddFill(FLinearColor::Black, FAnchors(0.0f, 0.0f, 1.0f, OpeningBarHeight));
	AddFill(FLinearColor::Black, FAnchors(0.0f, 1.0f - OpeningBarHeight, 1.0f, 1.0f));

	// place caption, bottom left above the bar
	{
		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		Column->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, LOCTEXT("CaptionKicker", "MONDAY, 08:40"), KochUI::Font("BoldCondensed", 16, 350), KochUI::Amber));
		Column->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, LOCTEXT("CaptionPlace", "KOCH HEADQUARTERS"), KochUI::Font("BoldCondensed", 38, 300), KochUI::Text));
		UCanvasPanelSlot* CaptionSlot = Canvas->AddChildToCanvas(Column);
		CaptionSlot->SetAnchors(FAnchors(0.0f, 1.0f - OpeningBarHeight));
		CaptionSlot->SetAlignment(FVector2D(0.0, 1.0));
		CaptionSlot->SetPosition(FVector2D(72.0, -28.0));
		CaptionSlot->SetAutoSize(true);
		Caption = Column;
		Caption->SetRenderOpacity(0.0f);
	}

	// the phone: a dark handset with one message notification
	{
		UVerticalBox* Card = WidgetTree->ConstructWidget<UVerticalBox>();
		Card->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, LOCTEXT("PhoneApp", "MESSAGES  ·  now"), KochUI::Font("Medium", 13), KochUI::TextDim, false))
			->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
		Card->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, LOCTEXT("PhoneSender", "KOCH Security"), KochUI::Font("Bold", 17), KochUI::Text, false));
		UTextBlock* Message = KochUI::MakeText(WidgetTree, LOCTEXT("PhoneMessage", "Your access has been revoked. Collect your belongings at the gate. Do not return to the premises. - KOCH HR"),
			KochUI::Font("Regular", 16), KochUI::Text, false);
		Message->SetAutoWrapText(true);
		Card->AddChildToVerticalBox(Message)->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 0.0f));
		UBorder* CardPlate = WidgetTree->ConstructWidget<UBorder>();
		CardPlate->SetBrush(KochUI::Brush(FLinearColor(1.0f, 1.0f, 1.0f, 0.1f), 14.0f));
		CardPlate->SetPadding(FMargin(16.0f, 12.0f));
		CardPlate->SetContent(Card);

		UVerticalBox* ScreenColumn = WidgetTree->ConstructWidget<UVerticalBox>();
		UTextBlock* Clock = KochUI::MakeText(WidgetTree, LOCTEXT("PhoneClock", "08:40"), KochUI::Font("Light", 44), KochUI::Text, false);
		Clock->SetJustification(ETextJustify::Center);
		ScreenColumn->AddChildToVerticalBox(Clock)->SetPadding(FMargin(0.0f, 40.0f, 0.0f, 36.0f));
		ScreenColumn->AddChildToVerticalBox(CardPlate);

		UBorder* Screen = WidgetTree->ConstructWidget<UBorder>();
		Screen->SetBrush(KochUI::Brush(FLinearColor(FColor(16, 18, 24)), 26.0f));
		Screen->SetPadding(FMargin(16.0f, 10.0f));
		Screen->SetContent(ScreenColumn);
		UBorder* Body = WidgetTree->ConstructWidget<UBorder>();
		Body->SetBrush(KochUI::Brush(FLinearColor(FColor(4, 4, 5)), 34.0f));
		Body->SetPadding(FMargin(10.0f));
		Body->SetContent(Screen);
		USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>();
		Size->SetWidthOverride(340.0f);
		Size->SetHeightOverride(620.0f);
		Size->SetContent(Body);

		UCanvasPanelSlot* PhoneSlot = Canvas->AddChildToCanvas(Size);
		PhoneSlot->SetAnchors(FAnchors(0.76f, 1.0f - OpeningBarHeight));
		PhoneSlot->SetAlignment(FVector2D(0.5, 0.85));
		PhoneSlot->SetAutoSize(true);
		Phone = Size;
		Phone->SetRenderTransformAngle(-4.0f);
		Phone->SetRenderTranslation(FVector2D(0.0, OpeningPhoneTravel));
	}

	SkipHint = KochUI::MakeText(WidgetTree, LOCTEXT("Skip", "PRESS ANY KEY TO SKIP"), KochUI::Font("BoldCondensed", 14, 350), KochUI::TextDim, false);
	UCanvasPanelSlot* SkipSlot = Canvas->AddChildToCanvas(SkipHint);
	SkipSlot->SetAnchors(FAnchors(1.0f, 1.0f));
	SkipSlot->SetAlignment(FVector2D(1.0, 0.5));
	SkipSlot->SetPosition(FVector2D(-48.0, -0.5 * OpeningBarHeight * 1080.0));
	SkipSlot->SetAutoSize(true);
	SkipHint->SetRenderOpacity(0.0f);

	FadeFromBlack = AddFill(FLinearColor::Black, FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
}

void UKochOpeningWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Elapsed += InDeltaTime;

	FadeFromBlack->SetRenderOpacity(1.0f - FMath::Clamp(Elapsed / 1.2f, 0.0f, 1.0f));
	Caption->SetRenderOpacity(OpeningWindow(Elapsed, OpeningCaptionIn, OpeningCaptionOut, 0.8f));
	SkipHint->SetRenderOpacity(FMath::Clamp(Elapsed - OpeningSkipAfter, 0.0f, 0.6f));

	const float SlideIn = FMath::InterpEaseOut(0.0f, 1.0f, FMath::Clamp((Elapsed - OpeningPhoneIn) / OpeningSlide, 0.0f, 1.0f), 3.0f);
	const float SlideOut = FMath::InterpEaseIn(0.0f, 1.0f, FMath::Clamp((Elapsed - OpeningPhoneOut) / OpeningSlide, 0.0f, 1.0f), 3.0f);
	Phone->SetRenderTranslation(FVector2D(0.0, OpeningPhoneTravel * (1.0f - SlideIn + SlideOut)));

	// the letterbox and hint leave over the last second, so the cut to play is soft
	SetRenderOpacity(FMath::Clamp(SceneLength - Elapsed, 0.0f, 1.0f));
}

void UKochOpeningWidget::RequestSkip()
{
	if (!bSkipped && Elapsed >= OpeningSkipAfter)
	{
		bSkipped = true;
		OnSkip.Broadcast();
	}
}

FReply UKochOpeningWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (!InKeyEvent.IsRepeat())
	{
		RequestSkip();
	}
	return FReply::Handled();
}

FReply UKochOpeningWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	RequestSkip();
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
