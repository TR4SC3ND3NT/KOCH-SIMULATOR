// See KochCinematicWidget.h. Built in code like UKochOpeningWidget (no Widget Blueprint to keep in sync).

#include "UI/KochCinematicWidget.h"
#include "Misc/App.h"
#include "UI/KochUIStyle.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "MovieSceneSequencePlayer.h"

#define LOCTEXT_NAMESPACE "KochCinematic"

namespace
{
	constexpr float CineBarHeight = 0.11f;      // letterbox bar, fraction of the screen height (~2.39:1 at 16:9)
	constexpr float CineBarSlide = 0.6f;        // s for the bars to slide in
	constexpr float CineSkipHold = 0.8f;        // s of holding any key to skip (a tap never skips by accident)
	constexpr float CineSkipBarWidth = 140.0f;  // slate units
	constexpr float CineFade = 0.35f;           // s, subtitle and caption fades

	float CineWindow(float T, float In, float Out, float Fade)
	{
		return FMath::Clamp((T - In) / Fade, 0.0f, 1.0f) * FMath::Clamp((Out - T) / Fade, 0.0f, 1.0f);
	}
}

void UKochCinematicWidget::NativeOnInitialized()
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
	TopBar = AddFill(FLinearColor::Black, FAnchors(0.0f, 0.0f, 1.0f, CineBarHeight));
	BottomBar = AddFill(FLinearColor::Black, FAnchors(0.0f, 1.0f - CineBarHeight, 1.0f, 1.0f));

	// place / time caption, bottom left on the bar's edge
	CaptionText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 30, 300), KochUI::Text);
	{
		UCanvasPanelSlot* CaptionSlot = Canvas->AddChildToCanvas(CaptionText);
		CaptionSlot->SetAnchors(FAnchors(0.0f, 1.0f - CineBarHeight));
		CaptionSlot->SetAlignment(FVector2D(0.0, 1.0));
		CaptionSlot->SetPosition(FVector2D(72.0, -24.0));
		CaptionSlot->SetAutoSize(true);
		CaptionText->SetRenderOpacity(0.0f);
	}

	// subtitles: speaker in amber over the line, centred inside the bottom bar
	{
		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		SpeakerText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 16, 250), KochUI::Amber);
		SpeakerText->SetJustification(ETextJustify::Center);
		Column->AddChildToVerticalBox(SpeakerText)->SetHorizontalAlignment(HAlign_Center);
		LineText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("Regular", 21), KochUI::Text);
		LineText->SetJustification(ETextJustify::Center);
		// a fixed wrap width: auto-wrap inside an auto-sized canvas slot collapsed to one word per line
		LineText->SetWrapTextAt(1100.0f);
		Column->AddChildToVerticalBox(LineText)->SetHorizontalAlignment(HAlign_Center);
		UCanvasPanelSlot* SubtitleSlot = Canvas->AddChildToCanvas(Column);
		SubtitleSlot->SetAnchors(FAnchors(0.5f, 1.0f - 0.5f * CineBarHeight));
		SubtitleSlot->SetAlignment(FVector2D(0.5, 0.5));
		SubtitleSlot->SetAutoSize(true);
		SubtitleBox = Column;
		SubtitleBox->SetRenderOpacity(0.0f);
	}

	// hold-to-skip hint with its progress bar, bottom right inside the bar
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		UHorizontalBoxSlot* HintSlot = Row->AddChildToHorizontalBox(
			KochUI::MakeText(WidgetTree, LOCTEXT("HoldSkip", "HOLD ANY KEY TO SKIP"), KochUI::Font("BoldCondensed", 13, 350), KochUI::TextDim, false));
		HintSlot->SetVerticalAlignment(VAlign_Center);
		HintSlot->SetPadding(FMargin(0.0f, 0.0f, 12.0f, 0.0f));
		USizeBox* Track = WidgetTree->ConstructWidget<USizeBox>();
		Track->SetWidthOverride(CineSkipBarWidth);
		Track->SetHeightOverride(3.0f);
		UBorder* TrackPlate = WidgetTree->ConstructWidget<UBorder>();
		TrackPlate->SetBrush(KochUI::Brush(FLinearColor(1.0f, 1.0f, 1.0f, 0.15f)));
		TrackPlate->SetPadding(FMargin(0.0f));
		UBorder* Fill = WidgetTree->ConstructWidget<UBorder>();
		Fill->SetBrush(KochUI::Brush(KochUI::Amber));
		Fill->SetRenderTransformPivot(FVector2D(0.0, 0.5)); // grows from the left
		Fill->SetRenderScale(FVector2D(0.0, 1.0));
		TrackPlate->SetContent(Fill);
		Track->SetContent(TrackPlate);
		Row->AddChildToHorizontalBox(Track)->SetVerticalAlignment(VAlign_Center);
		UCanvasPanelSlot* SkipSlot = Canvas->AddChildToCanvas(Row);
		SkipSlot->SetAnchors(FAnchors(1.0f, 1.0f));
		SkipSlot->SetAlignment(FVector2D(1.0, 0.5));
		SkipSlot->SetPosition(FVector2D(-48.0, -0.5 * CineBarHeight * 1080.0));
		SkipSlot->SetAutoSize(true);
		SkipBox = Row;
		SkipFill = Fill;
		SkipBox->SetRenderOpacity(0.0f);
	}

	FadeFromBlack = AddFill(FLinearColor::Black, FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
	FadeFromBlack->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UKochCinematicWidget::Setup(const UKochCinematicData& Data, UMovieSceneSequencePlayer* InPlayer)
{
	Player = InPlayer;
	Lines = Data.Lines;
	Lines.Sort([](const FKochCinematicLine& A, const FKochCinematicLine& B) { return A.Time < B.Time; });
	CaptionTime = Data.CaptionTime;
	CaptionDuration = Data.Caption.IsEmpty() ? 0.0f : Data.CaptionDuration;
	FadeInSeconds = Data.FadeInSeconds;
	bSkippable = Data.bSkippable && !FApp::IsUnattended(); // a recording must not be skipped by whoever uses the PC
	bLetterbox = Data.bLetterbox;
	SceneLength = InPlayer ? FMath::Max(InPlayer->GetDuration().AsSeconds(), 0.1f) : 1.0f;
	if (CaptionText)
	{
		CaptionText->SetText(Data.Caption);
	}
	if (!bLetterbox && TopBar && BottomBar)
	{
		TopBar->SetVisibility(ESlateVisibility::Collapsed);
		BottomBar->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UKochCinematicWidget::ShowLine(int32 Index)
{
	ShownLine = Index;
	if (Lines.IsValidIndex(Index))
	{
		SpeakerText->SetText(Lines[Index].Speaker);
		SpeakerText->SetVisibility(Lines[Index].Speaker.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		LineText->SetText(Lines[Index].Line);
	}
}

void UKochCinematicWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Elapsed += InDeltaTime;
	const UMovieSceneSequencePlayer* SequencePlayer = Player.Get();
	const float T = SequencePlayer ? static_cast<float>(SequencePlayer->GetCurrentTime().AsSeconds()) : Elapsed;

	// bars slide in from the screen edges and leave over the last half second
	if (bLetterbox)
	{
		const float In = FMath::InterpEaseOut(0.0f, 1.0f, FMath::Clamp(Elapsed / CineBarSlide, 0.0f, 1.0f), 3.0f);
		const float Out = FMath::Clamp((SceneLength - T) / 0.5f, 0.0f, 1.0f);
		const float Shown = In * Out;
		const float Travel = CineBarHeight * 1080.0f * (1.0f - Shown);
		TopBar->SetRenderTranslation(FVector2D(0.0, -Travel));
		BottomBar->SetRenderTranslation(FVector2D(0.0, Travel));
	}
	if (FadeInSeconds > 0.0f)
	{
		FadeFromBlack->SetRenderOpacity(1.0f - FMath::Clamp(Elapsed / FadeInSeconds, 0.0f, 1.0f));
	}
	else
	{
		FadeFromBlack->SetRenderOpacity(0.0f);
	}

	CaptionText->SetRenderOpacity(CaptionDuration > 0.0f ? CineWindow(T, CaptionTime, CaptionTime + CaptionDuration, CineFade) : 0.0f);

	// the latest line whose time has come, shown for its duration
	int32 Current = INDEX_NONE;
	for (int32 i = 0; i < Lines.Num() && Lines[i].Time <= T; ++i)
	{
		Current = i;
	}
	float SubtitleOpacity = 0.0f;
	if (Current != INDEX_NONE)
	{
		const FKochCinematicLine& Line = Lines[Current];
		const float Duration = Line.Duration > 0.0f ? Line.Duration : UKochNarrativeSubsystem::ReadingTime(Line.Line);
		SubtitleOpacity = CineWindow(T, Line.Time, Line.Time + Duration, 0.2f);
		if (Current != ShownLine)
		{
			ShowLine(Current);
		}
	}
	SubtitleBox->SetRenderOpacity(SubtitleOpacity);

	// hold to skip
	if (bSkippable && !bSkipped)
	{
		SkipHeld = HeldInputs > 0 ? SkipHeld + InDeltaTime : FMath::Max(0.0f, SkipHeld - 2.0f * InDeltaTime);
		SkipFill->SetRenderScale(FVector2D(FMath::Clamp(SkipHeld / CineSkipHold, 0.0f, 1.0f), 1.0));
		const float HintTarget = (HeldInputs > 0 || SkipHeld > 0.0f) ? 1.0f : 0.0f;
		SkipBox->SetRenderOpacity(FMath::FInterpConstantTo(SkipBox->GetRenderOpacity(), HintTarget, InDeltaTime, 4.0f));
		if (SkipHeld >= CineSkipHold)
		{
			bSkipped = true;
			OnSkip.Broadcast();
		}
	}
}

FReply UKochCinematicWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (!InKeyEvent.IsRepeat())
	{
		++HeldInputs;
	}
	return FReply::Handled();
}

FReply UKochCinematicWidget::NativeOnKeyUp(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	HeldInputs = FMath::Max(0, HeldInputs - 1);
	return FReply::Handled();
}

FReply UKochCinematicWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	++HeldInputs;
	return FReply::Handled();
}

FReply UKochCinematicWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	HeldInputs = FMath::Max(0, HeldInputs - 1);
	return FReply::Handled();
}

void UKochCinematicWidget::NativeOnFocusLost(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnFocusLost(InFocusEvent);
	HeldInputs = 0; // a key released while another window had focus never reaches us
}

#undef LOCTEXT_NAMESPACE
