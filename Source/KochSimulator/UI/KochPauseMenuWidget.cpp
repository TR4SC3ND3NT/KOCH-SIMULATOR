// See KochPauseMenuWidget.h.

#include "UI/KochPauseMenuWidget.h"
#include "UI/KochMenuButton.h"
#include "Components/Button.h"
#include "UI/KochSettingsWidget.h"
#include "UI/KochUIStyle.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Kismet/KismetSystemLibrary.h"

#define LOCTEXT_NAMESPACE "KochPause"

void UKochPauseMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);

	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;
	UBorder* Scrim = WidgetTree->ConstructWidget<UBorder>();
	Scrim->SetBrush(KochUI::Brush(FLinearColor(0.0f, 0.0f, 0.0f, 0.62f)));
	UCanvasPanelSlot* ScrimSlot = Canvas->AddChildToCanvas(Scrim);
	ScrimSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
	ScrimSlot->SetOffsets(FMargin(0.0f));

	Column = WidgetTree->ConstructWidget<UVerticalBox>();
	UCanvasPanelSlot* ColumnSlot = Canvas->AddChildToCanvas(Column);
	ColumnSlot->SetAnchors(FAnchors(0.08f, 0.3f));
	ColumnSlot->SetAutoSize(true);

	Column->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, LOCTEXT("Paused", "PAUSED"), KochUI::Font("BoldCondensed", 56, 260), KochUI::Text));
	UBorder* Rule = WidgetTree->ConstructWidget<UBorder>();
	Rule->SetBrush(KochUI::Brush(KochUI::Amber));
	USizeBox* RuleSize = WidgetTree->ConstructWidget<USizeBox>();
	RuleSize->SetWidthOverride(80.0f);
	RuleSize->SetHeightOverride(3.0f);
	RuleSize->SetContent(Rule);
	Column->AddChildToVerticalBox(RuleSize)->SetPadding(FMargin(2.0f, 6.0f, 0.0f, 18.0f));

	// a stranger who opens the menu is often lost: repeat what to do
	Column->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, LOCTEXT("Objective", "OBJECTIVE"), KochUI::Font("BoldCondensed", 13, 300), KochUI::Amber));
	ObjectiveText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("Medium", 19), KochUI::Text);
	ObjectiveText->SetAutoWrapText(true);
	USizeBox* ObjectiveSize = WidgetTree->ConstructWidget<USizeBox>();
	ObjectiveSize->SetMaxDesiredWidth(520.0f);
	ObjectiveSize->SetContent(ObjectiveText);
	Column->AddChildToVerticalBox(ObjectiveSize)->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 30.0f));

	const TPair<FText, int32> Entries[] =
	{
		{ LOCTEXT("Resume", "RESUME"), 0 },
		{ LOCTEXT("Settings", "SETTINGS"), 1 },
		{ LOCTEXT("MainMenu", "MAIN MENU"), 2 },
		{ LOCTEXT("Quit", "QUIT"), 3 },
	};
	for (const TPair<FText, int32>& Entry : Entries)
	{
		UKochMenuButton* Button = WidgetTree->ConstructWidget<UKochMenuButton>(UKochMenuButton::StaticClass());
		Button->Setup(Entry.Key, 30);
		switch (Entry.Value)
		{
		case 0: Button->OnClickedNative.AddWeakLambda(this, [this]() { OnResume.Broadcast(); }); break;
		case 1: Button->OnClickedNative.AddUObject(this, &UKochPauseMenuWidget::HandleSettings); break;
		case 2: Button->OnClickedNative.AddWeakLambda(this, [this]() { OnMainMenu.Broadcast(); }); break;
		default: Button->OnClickedNative.AddUObject(this, &UKochPauseMenuWidget::HandleQuit); break;
		}
		Column->AddChildToVerticalBox(Button)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));
		if (!FirstButton)
		{
			FirstButton = Button;
		}
	}
}

void UKochPauseMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	const UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this);
	const FText Objective = Narrative ? Narrative->GetObjective() : FText::GetEmpty();
	ObjectiveText->SetText(Objective.IsEmpty() ? LOCTEXT("NoObjective", "-") : Objective);
}

void UKochPauseMenuWidget::NativeDestruct()
{
	if (Settings)
	{
		Settings->RemoveFromParent();
		Settings = nullptr;
	}
	Super::NativeDestruct();
}

void UKochPauseMenuWidget::HandleSettings()
{
	if (Settings)
	{
		return;
	}
	Settings = CreateWidget<UKochSettingsWidget>(GetOwningPlayer(), UKochSettingsWidget::StaticClass());
	Settings->OnClosed.AddUObject(this, &UKochPauseMenuWidget::HandleSettingsClosed);
	Settings->AddToPlayerScreen(30);
	Settings->FocusFirst();
	Column->SetVisibility(ESlateVisibility::Hidden);
}

void UKochPauseMenuWidget::HandleSettingsClosed()
{
	if (Settings)
	{
		Settings->RemoveFromParent();
		Settings = nullptr;
	}
	Column->SetVisibility(ESlateVisibility::Visible);
	FocusDefault();
}

void UKochPauseMenuWidget::HandleQuit()
{
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}

#undef LOCTEXT_NAMESPACE

void UKochPauseMenuWidget::FocusDefault()
{
	if (FirstButton && FirstButton->GetButton())
	{
		FirstButton->GetButton()->SetKeyboardFocus();
	}
}
