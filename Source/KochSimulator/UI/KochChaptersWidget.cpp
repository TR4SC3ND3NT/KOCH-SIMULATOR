// See KochChaptersWidget.h.

#include "UI/KochChaptersWidget.h"
#include "Save/KochSaveSubsystem.h"
#include "UI/KochMenuButton.h"
#include "UI/KochUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Engine/Texture2D.h"

#define LOCTEXT_NAMESPACE "KochChapters"

namespace
{
	constexpr float ChapterThumbWidth = 320.0f;  // slate units, 16:9
	constexpr float ChapterThumbHeight = 180.0f;
	constexpr float ChapterPanelWidth = 1100.0f;
}

////////////////////////////////////////////////////////////////////
// Card

void UKochChapterCard::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Button = WidgetTree->ConstructWidget<UButton>();
	Button->SetStyle(KochUI::ButtonStyle(KochUI::Amber.CopyWithNewOpacity(0.12f), 3.0f));
	Button->SetBackgroundColor(FLinearColor::White);
	Button->OnClicked.AddDynamic(this, &UKochChapterCard::HandleClicked);
	Button->OnHovered.AddDynamic(this, &UKochChapterCard::HandleHovered);
	WidgetTree->RootWidget = Button;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	Button->SetContent(Column);

	Thumbnail = WidgetTree->ConstructWidget<UImage>();
	Thumbnail->SetBrush(KochUI::Brush(KochUI::Charcoal));
	USizeBox* ThumbSize = WidgetTree->ConstructWidget<USizeBox>();
	ThumbSize->SetWidthOverride(ChapterThumbWidth);
	ThumbSize->SetHeightOverride(ChapterThumbHeight);
	ThumbSize->SetContent(Thumbnail);
	Column->AddChildToVerticalBox(ThumbSize)->SetPadding(FMargin(8.0f, 8.0f, 8.0f, 6.0f));

	CaptionText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 24, 120), KochUI::Text);
	Column->AddChildToVerticalBox(CaptionText)->SetPadding(FMargin(10.0f, 0.0f, 8.0f, 0.0f));
	DetailText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("Regular", 14), KochUI::TextDim, false);
	Column->AddChildToVerticalBox(DetailText)->SetPadding(FMargin(10.0f, 0.0f, 8.0f, 10.0f));
}

void UKochChapterCard::Setup(FName InChapterId, const FText& Caption, const FText& Detail, UTexture2D* Image)
{
	ChapterId = InChapterId;
	CaptionText->SetText(Caption.ToUpper());
	DetailText->SetText(Detail);
	if (Image)
	{
		Thumbnail->SetBrushFromTexture(Image, false);
		Thumbnail->SetDesiredSizeOverride(FVector2D(ChapterThumbWidth, ChapterThumbHeight));
	}
}

void UKochChapterCard::HandleClicked()
{
	KochUI::PlayUISound(this, true);
	OnChosen.Broadcast(ChapterId);
}

void UKochChapterCard::HandleHovered()
{
	KochUI::PlayUISound(this, false);
}

////////////////////////////////////////////////////////////////////
// Screen

FText UKochChaptersWidget::FormatDate(const FDateTime& Time)
{
	return FText::FromString(Time.ToString(TEXT("%d.%m.%Y %H:%M")));
}

void UKochChaptersWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);

	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;
	UBorder* Scrim = WidgetTree->ConstructWidget<UBorder>();
	Scrim->SetBrush(KochUI::Brush(KochUI::Charcoal.CopyWithNewOpacity(0.9f)));
	UCanvasPanelSlot* ScrimSlot = Canvas->AddChildToCanvas(Scrim);
	ScrimSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
	ScrimSlot->SetOffsets(FMargin(0.0f));

	UVerticalBox* Panel = WidgetTree->ConstructWidget<UVerticalBox>();
	USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>();
	PanelSize->SetWidthOverride(ChapterPanelWidth);
	PanelSize->SetContent(Panel);
	UCanvasPanelSlot* PanelSlot = Canvas->AddChildToCanvas(PanelSize);
	PanelSlot->SetAnchors(FAnchors(0.5f, 0.08f, 0.5f, 0.92f));
	PanelSlot->SetAlignment(FVector2D(0.5, 0.0));
	PanelSlot->SetOffsets(FMargin(0.0f, 0.0f, ChapterPanelWidth, 0.0f));

	Panel->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, LOCTEXT("Title", "CHAPTERS"), KochUI::Font("BoldCondensed", 40, 200), KochUI::Text))
		->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));
	UBorder* Rule = WidgetTree->ConstructWidget<UBorder>();
	Rule->SetBrush(KochUI::Brush(KochUI::Amber));
	USizeBox* RuleSize = WidgetTree->ConstructWidget<USizeBox>();
	RuleSize->SetHeightOverride(2.0f);
	RuleSize->SetWidthOverride(72.0f);
	RuleSize->SetContent(Rule);
	Panel->AddChildToVerticalBox(RuleSize)->SetHorizontalAlignment(HAlign_Left);

	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	UVerticalBoxSlot* ScrollSlot = Panel->AddChildToVerticalBox(Scroll);
	ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ScrollSlot->SetPadding(FMargin(0.0f, 20.0f));
	Cards = WidgetTree->ConstructWidget<UWrapBox>();
	Cards->SetInnerSlotPadding(FVector2D(16.0, 16.0));
	Scroll->AddChild(Cards);

	if (UKochSaveSubsystem* Saves = UKochSaveSubsystem::Get(this))
	{
		for (const FKochSavedChapter& Chapter : Saves->GetChapters())
		{
			UKochChapterCard* Card = WidgetTree->ConstructWidget<UKochChapterCard>(UKochChapterCard::StaticClass());
			Card->Setup(Chapter.Run.CheckpointId, Chapter.Caption, FormatDate(Chapter.SavedAt), Saves->GetChapterImage(Chapter.Run.CheckpointId));
			Card->OnChosen.AddUObject(this, &UKochChaptersWidget::HandleChosen);
			Cards->AddChildToWrapBox(Card);
			if (!FirstCard)
			{
				FirstCard = Card;
			}
		}
	}
	if (!FirstCard)
	{
		Cards->AddChildToWrapBox(KochUI::MakeText(WidgetTree, LOCTEXT("None", "No chapters yet. Reach a checkpoint to unlock one."),
			KochUI::Font("Regular", 18), KochUI::TextDim, false));
	}

	BackButton = WidgetTree->ConstructWidget<UKochMenuButton>(UKochMenuButton::StaticClass());
	BackButton->Setup(LOCTEXT("Back", "BACK"), 26);
	BackButton->OnClickedNative.AddUObject(this, &UKochChaptersWidget::Close);
	Panel->AddChildToVerticalBox(BackButton)->SetHorizontalAlignment(HAlign_Left);
}

void UKochChaptersWidget::FocusFirst()
{
	if (FirstCard && FirstCard->GetButton())
	{
		FirstCard->GetButton()->SetKeyboardFocus();
	}
	else if (BackButton && BackButton->GetButton())
	{
		BackButton->GetButton()->SetKeyboardFocus();
	}
	else
	{
		SetKeyboardFocus();
	}
}

FReply UKochChaptersWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape || InKeyEvent.GetKey() == EKeys::Gamepad_FaceButton_Right)
	{
		Close();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UKochChaptersWidget::HandleChosen(FName CheckpointId)
{
	OnChapterChosen.Broadcast(CheckpointId);
}

void UKochChaptersWidget::Close()
{
	OnClosed.Broadcast();
}

#undef LOCTEXT_NAMESPACE
