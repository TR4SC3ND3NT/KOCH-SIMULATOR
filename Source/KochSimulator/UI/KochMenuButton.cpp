// See KochMenuButton.h.

#include "UI/KochMenuButton.h"
#include "UI/KochUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"

void UKochMenuButton::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Button = WidgetTree->ConstructWidget<UButton>();
	Button->SetStyle(KochUI::ButtonStyle(KochUI::Amber.CopyWithNewOpacity(0.08f)));
	Button->SetBackgroundColor(FLinearColor::White);
	Button->OnClicked.AddDynamic(this, &UKochMenuButton::HandleClicked);
	Button->OnHovered.AddDynamic(this, &UKochMenuButton::HandleHovered);
	Button->OnUnhovered.AddDynamic(this, &UKochMenuButton::HandleUnhovered);
	WidgetTree->RootWidget = Button;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
	Button->SetContent(Row);

	// 4 px amber bar, hidden until hover
	Bar = WidgetTree->ConstructWidget<UBorder>();
	Bar->SetBrush(KochUI::Brush(KochUI::Amber));
	Bar->SetRenderOpacity(0.0f);
	USizeBox* BarSize = WidgetTree->ConstructWidget<USizeBox>();
	BarSize->SetWidthOverride(4.0f);
	BarSize->SetContent(Bar);
	UHorizontalBoxSlot* BarSlot = Row->AddChildToHorizontalBox(BarSize);
	BarSlot->SetVerticalAlignment(VAlign_Fill);

	Label = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 28, 120), KochUI::Text);
	UHorizontalBoxSlot* LabelSlot = Row->AddChildToHorizontalBox(Label);
	LabelSlot->SetVerticalAlignment(VAlign_Center);
	LabelSlot->SetPadding(FMargin(14.0f, 4.0f, 24.0f, 4.0f));
}

void UKochMenuButton::Setup(const FText& InLabel, int32 FontSize)
{
	if (Label)
	{
		Label->SetText(InLabel);
		Label->SetFont(KochUI::Font("BoldCondensed", FontSize, 120));
	}
}

void UKochMenuButton::HandleClicked()
{
	KochUI::PlayUISound(this, true);
	OnClickedNative.Broadcast();
}

void UKochMenuButton::HandleHovered()
{
	bHovered = true;
	KochUI::PlayUISound(this, false);
	SetLit(true);
}

void UKochMenuButton::HandleUnhovered()
{
	bHovered = false;
	SetLit(bFocused);
}

// keyboard / gamepad focus lights the button like a hover, so menus can be used without a mouse
void UKochMenuButton::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);
	if (!bFocused && !bHovered && InFocusEvent.GetCause() == EFocusCause::Navigation)
	{
		KochUI::PlayUISound(this, false);
	}
	// a mouse click also focuses the button; only keyboard / gamepad focus keeps it lit
	bFocused = InFocusEvent.GetCause() != EFocusCause::Mouse;
	SetLit(bFocused || bHovered);
}

void UKochMenuButton::NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnRemovedFromFocusPath(InFocusEvent);
	bFocused = false;
	SetLit(bHovered);
}

void UKochMenuButton::SetLit(bool bLit)
{
	Bar->SetRenderOpacity(bLit ? 1.0f : 0.0f);
	Label->SetColorAndOpacity(FSlateColor(bLit ? KochUI::Amber : KochUI::Text));
}
