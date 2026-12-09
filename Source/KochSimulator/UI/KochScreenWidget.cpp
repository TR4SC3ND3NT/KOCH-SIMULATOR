// See KochScreenWidget.h.

#include "UI/KochScreenWidget.h"
#include "UI/KochUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

#define LOCTEXT_NAMESPACE "KochScreen"

namespace
{
	const FLinearColor ScreenBack(FColor(9, 11, 15));
	const FLinearColor ScreenAlarmBack(FColor(46, 6, 5));
	const FLinearColor ScreenBar(FColor(20, 23, 29));
	const FLinearColor ScreenCalmGreen(FColor(92, 196, 120));
}

void UKochScreenWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Background = WidgetTree->ConstructWidget<UBorder>();
	Background->SetBrush(KochUI::Brush(ScreenBack));
	Background->SetPadding(FMargin(0.0f));
	WidgetTree->RootWidget = Background;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	Background->SetContent(Column);

	// letterhead
	UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>();
	UBorder* TopBar = WidgetTree->ConstructWidget<UBorder>();
	TopBar->SetBrush(KochUI::Brush(ScreenBar));
	TopBar->SetPadding(FMargin(64.0f, 26.0f));
	TopBar->SetContent(Top);
	Column->AddChildToVerticalBox(TopBar);
	Top->AddChildToHorizontalBox(KochUI::MakeText(WidgetTree, LOCTEXT("Brand", "KOCH"), KochUI::Font("Black", 60, 420), KochUI::Text, false))
		->SetVerticalAlignment(VAlign_Center);
	UHorizontalBoxSlot* Gap = Top->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USizeBox>());
	Gap->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	DepartmentText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 30, 300), KochUI::TextDim, false);
	Top->AddChildToHorizontalBox(DepartmentText)->SetVerticalAlignment(VAlign_Center);

	// notice
	UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>();
	UVerticalBoxSlot* BodySlot = Column->AddChildToVerticalBox(Body);
	BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	BodySlot->SetPadding(FMargin(64.0f, 70.0f, 64.0f, 40.0f));
	KickerText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 34, 350), KochUI::Amber, false);
	Body->AddChildToVerticalBox(KickerText)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 18.0f));
	MessageText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 78), KochUI::Text, false);
	MessageText->SetAutoWrapText(true);
	MessageText->SetLineHeightPercentage(1.05f);
	Body->AddChildToVerticalBox(MessageText);

	// security status
	UHorizontalBox* Status = WidgetTree->ConstructWidget<UHorizontalBox>();
	StatusBar = WidgetTree->ConstructWidget<UBorder>();
	StatusBar->SetBrush(KochUI::Brush(ScreenBar));
	StatusBar->SetPadding(FMargin(64.0f, 22.0f));
	StatusBar->SetContent(Status);
	Column->AddChildToVerticalBox(StatusBar);
	Status->AddChildToHorizontalBox(KochUI::MakeText(WidgetTree, LOCTEXT("Status", "SECURITY STATUS"), KochUI::Font("BoldCondensed", 30, 300), KochUI::TextDim, false))
		->SetVerticalAlignment(VAlign_Center);
	StatusText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 34, 300), ScreenCalmGreen, false);
	Status->AddChildToHorizontalBox(StatusText)->SetPadding(FMargin(28.0f, 0.0f, 0.0f, 0.0f));

	SetAlert(EKochAlertLevel::Calm);
}

void UKochScreenWidget::SetDepartment(const FText& Department)
{
	DepartmentText->SetText(Department);
}

void UKochScreenWidget::SetNotice(const FText& Kicker, const FText& Message)
{
	KickerText->SetText(Kicker);
	MessageText->SetText(Message);
}

void UKochScreenWidget::SetAlert(EKochAlertLevel Level)
{
	switch (Level)
	{
	case EKochAlertLevel::Alarm:
		StatusText->SetText(LOCTEXT("Lockdown", "LOCKDOWN"));
		StatusText->SetColorAndOpacity(FSlateColor(KochUI::Text));
		StatusBar->SetBrushColor(KochUI::Danger);
		Background->SetBrushColor(ScreenAlarmBack);
		KickerText->SetColorAndOpacity(FSlateColor(KochUI::Danger));
		break;
	case EKochAlertLevel::Search:
		StatusText->SetText(LOCTEXT("Search", "SEARCH IN PROGRESS"));
		StatusText->SetColorAndOpacity(FSlateColor(KochUI::Amber));
		StatusBar->SetBrushColor(ScreenBar);
		Background->SetBrushColor(ScreenBack);
		KickerText->SetColorAndOpacity(FSlateColor(KochUI::Amber));
		break;
	case EKochAlertLevel::Suspicious:
		StatusText->SetText(LOCTEXT("Elevated", "ELEVATED"));
		StatusText->SetColorAndOpacity(FSlateColor(KochUI::Amber));
		StatusBar->SetBrushColor(ScreenBar);
		Background->SetBrushColor(ScreenBack);
		KickerText->SetColorAndOpacity(FSlateColor(KochUI::Amber));
		break;
	default:
		StatusText->SetText(LOCTEXT("Normal", "NORMAL"));
		StatusText->SetColorAndOpacity(FSlateColor(ScreenCalmGreen));
		StatusBar->SetBrushColor(ScreenBar);
		Background->SetBrushColor(ScreenBack);
		KickerText->SetColorAndOpacity(FSlateColor(KochUI::Amber));
		break;
	}
	StatusBar->SetRenderOpacity(1.0f);
}

void UKochScreenWidget::SetBlinkOn(bool bOn)
{
	StatusBar->SetRenderOpacity(bOn ? 1.0f : 0.35f);
}

#undef LOCTEXT_NAMESPACE
