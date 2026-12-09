// See KochDocumentWidget.h.

#include "UI/KochDocumentWidget.h"
#include "UI/KochUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

#define LOCTEXT_NAMESPACE "KochDocumentWidget"

TWeakObjectPtr<UKochDocumentWidget> UKochDocumentWidget::Current;

namespace
{
	const FLinearColor DocPaper(FColor(236, 231, 218));
	const FLinearColor DocInk(FColor(28, 28, 32));
	const FLinearColor DocInkDim(FColor(96, 92, 86));
	const FLinearColor DocMailBack(FColor(24, 26, 30));
	const FLinearColor DocMailBar(FColor(13, 14, 17));
	constexpr float DocMinOpenSeconds = 0.3f;
}

UKochDocumentWidget* UKochDocumentWidget::Open(APlayerController* Player, const FKochDocument& Document)
{
	if (!Player || Current.IsValid() || Player->IsPaused())
	{
		return nullptr;
	}
	UKochDocumentWidget* Widget = CreateWidget<UKochDocumentWidget>(Player, UKochDocumentWidget::StaticClass());
	Widget->Build(Document);
	Widget->AddToPlayerScreen(40);
	Current = Widget;

	Player->SetPause(true);
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Widget->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
	Player->SetInputMode(Mode);
	Player->SetShowMouseCursor(true);
	return Widget;
}

void UKochDocumentWidget::Close()
{
	APlayerController* Player = GetOwningPlayer();
	RemoveFromParent();
	Current = nullptr;
	if (Player)
	{
		Player->SetPause(false);
		Player->SetInputMode(FInputModeGameOnly());
		Player->SetShowMouseCursor(false);
	}
}

void UKochDocumentWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);

	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;
	UBorder* Scrim = WidgetTree->ConstructWidget<UBorder>();
	Scrim->SetBrush(KochUI::Brush(FLinearColor(0.0f, 0.0f, 0.0f, 0.72f)));
	UCanvasPanelSlot* ScrimSlot = Canvas->AddChildToCanvas(Scrim);
	ScrimSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
	ScrimSlot->SetOffsets(FMargin(0.0f));

	Sheet = WidgetTree->ConstructWidget<UVerticalBox>();
	UCanvasPanelSlot* SheetSlot = Canvas->AddChildToCanvas(Sheet);
	SheetSlot->SetAnchors(FAnchors(0.5f, 0.5f));
	SheetSlot->SetAlignment(FVector2D(0.5, 0.5));
	SheetSlot->SetAutoSize(true);
}

void UKochDocumentWidget::Build(const FKochDocument& Document)
{
	const bool bMail = Document.Kind == EKochDocumentKind::Email;
	const FLinearColor Ink = bMail ? KochUI::Text : DocInk;

	UVerticalBox* Page = WidgetTree->ConstructWidget<UVerticalBox>();
	UBorder* PagePlate = WidgetTree->ConstructWidget<UBorder>();
	PagePlate->SetBrush(KochUI::Brush(bMail ? DocMailBack : DocPaper, bMail ? 6.0f : 1.0f));
	PagePlate->SetPadding(FMargin(0.0f));
	PagePlate->SetContent(Page);
	USizeBox* PageSize = WidgetTree->ConstructWidget<USizeBox>();
	PageSize->SetWidthOverride(780.0f);
	PageSize->SetContent(PagePlate);
	Sheet->AddChildToVerticalBox(PageSize);

	auto AddText = [this](UVerticalBox* Box, const FText& Text, const FSlateFontInfo& Font, const FLinearColor& Color, const FMargin& TextPadding)
	{
		UTextBlock* Block = KochUI::MakeText(WidgetTree, Text, Font, Color, false);
		Block->SetAutoWrapText(true);
		Box->AddChildToVerticalBox(Block)->SetPadding(TextPadding);
		return Block;
	};
	auto AddField = [this](UVerticalBox* Box, const FText& Label, const FText& Value, const FLinearColor& LabelColor, const FLinearColor& ValueColor)
	{
		if (Value.IsEmpty())
		{
			return;
		}
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		USizeBox* LabelSize = WidgetTree->ConstructWidget<USizeBox>();
		LabelSize->SetWidthOverride(92.0f);
		LabelSize->SetContent(KochUI::MakeText(WidgetTree, Label, KochUI::Font("BoldCondensed", 15, 150), LabelColor, false));
		Row->AddChildToHorizontalBox(LabelSize);
		UTextBlock* ValueText = KochUI::MakeText(WidgetTree, Value, KochUI::Font("Medium", 16), ValueColor, false);
		ValueText->SetAutoWrapText(true);
		Row->AddChildToHorizontalBox(ValueText)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Box->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.0f, 2.0f));
	};

	// --- header
	UVerticalBox* Header = WidgetTree->ConstructWidget<UVerticalBox>();
	UBorder* HeaderPlate = WidgetTree->ConstructWidget<UBorder>();
	HeaderPlate->SetBrush(KochUI::Brush(bMail ? DocMailBar : FLinearColor::Transparent));
	HeaderPlate->SetPadding(FMargin(40.0f, bMail ? 18.0f : 36.0f, 40.0f, 18.0f));
	HeaderPlate->SetContent(Header);
	Page->AddChildToVerticalBox(HeaderPlate);

	switch (Document.Kind)
	{
	case EKochDocumentKind::Memo:
		AddText(Header, LOCTEXT("Letterhead", "KOCH"), KochUI::Font("Black", 30, 420), DocInk, FMargin(0.0f));
		AddText(Header, LOCTEXT("MemoKind", "INTERNAL MEMORANDUM"), KochUI::Font("BoldCondensed", 13, 350), DocInkDim, FMargin(0.0f, 0.0f, 0.0f, 16.0f));
		AddField(Header, LOCTEXT("From", "FROM"), Document.Sender, DocInkDim, DocInk);
		AddField(Header, LOCTEXT("To", "TO"), Document.Recipient, DocInkDim, DocInk);
		AddField(Header, LOCTEXT("Date", "DATE"), Document.Date, DocInkDim, DocInk);
		AddField(Header, LOCTEXT("Subject", "RE"), Document.Title, DocInkDim, DocInk);
		break;
	case EKochDocumentKind::Email:
		AddText(Header, LOCTEXT("MailClient", "KOCH MAIL"), KochUI::Font("BoldCondensed", 14, 350), KochUI::Amber, FMargin(0.0f, 0.0f, 0.0f, 12.0f));
		AddText(Header, Document.Title, KochUI::Font("Bold", 22), KochUI::Text, FMargin(0.0f, 0.0f, 0.0f, 10.0f));
		AddField(Header, LOCTEXT("MailFrom", "From"), Document.Sender, KochUI::TextDim, KochUI::Text);
		AddField(Header, LOCTEXT("MailTo", "To"), Document.Recipient, KochUI::TextDim, KochUI::Text);
		AddField(Header, LOCTEXT("MailDate", "Sent"), Document.Date, KochUI::TextDim, KochUI::Text);
		break;
	default: // handwritten note
		if (!Document.Title.IsEmpty())
		{
			AddText(Header, Document.Title, KochUI::Font("BoldItalic", 22), DocInk, FMargin(0.0f));
		}
		break;
	}

	if (Document.Kind == EKochDocumentKind::Memo)
	{
		UBorder* Rule = WidgetTree->ConstructWidget<UBorder>();
		Rule->SetBrush(KochUI::Brush(DocInk.CopyWithNewOpacity(0.5f)));
		USizeBox* RuleSize = WidgetTree->ConstructWidget<USizeBox>();
		RuleSize->SetHeightOverride(1.0f);
		RuleSize->SetContent(Rule);
		Page->AddChildToVerticalBox(RuleSize)->SetPadding(FMargin(40.0f, 0.0f));
	}

	// --- body, scrolls when long
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	UVerticalBox* BodyBox = WidgetTree->ConstructWidget<UVerticalBox>();
	Scroll->AddChild(BodyBox);
	AddText(BodyBox, Document.Body, KochUI::Font(Document.Kind == EKochDocumentKind::Note ? "Italic" : "Regular", 19), Ink, FMargin(0.0f))
		->SetLineHeightPercentage(1.2f);
	USizeBox* BodySize = WidgetTree->ConstructWidget<USizeBox>();
	BodySize->SetMaxDesiredHeight(520.0f);
	BodySize->SetContent(Scroll);
	Page->AddChildToVerticalBox(BodySize)->SetPadding(FMargin(40.0f, 22.0f, 40.0f, 40.0f));

	UTextBlock* Hint = KochUI::MakeText(WidgetTree, LOCTEXT("CloseHint", "E / ESC   CLOSE"), KochUI::Font("BoldCondensed", 14, 300), KochUI::TextDim);
	Sheet->AddChildToVerticalBox(Hint)->SetPadding(FMargin(0.0f, 14.0f, 0.0f, 0.0f));
	Cast<UVerticalBoxSlot>(Hint->Slot)->SetHorizontalAlignment(HAlign_Right);
}

void UKochDocumentWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	OpenTime += InDeltaTime; // Slate time: runs while the game is paused
}

FReply UKochDocumentWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	const bool bCloseKey = Key == EKeys::E || Key == EKeys::Escape || Key == EKeys::SpaceBar || Key == EKeys::Enter
		|| Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Gamepad_FaceButton_Bottom;
	if (bCloseKey && !InKeyEvent.IsRepeat() && OpenTime >= DocMinOpenSeconds)
	{
		Close();
	}
	return FReply::Handled();
}

FReply UKochDocumentWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && OpenTime >= DocMinOpenSeconds)
	{
		Close();
	}
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
