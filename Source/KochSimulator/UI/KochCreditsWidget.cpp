// See KochCreditsWidget.h.

#include "UI/KochCreditsWidget.h"
#include "UI/KochUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

#define LOCTEXT_NAMESPACE "KochCredits"

namespace
{
	constexpr float CreditsSpeed = 55.0f;      // slate units per second
	constexpr float CreditsStartY = 1080.0f;   // starts below a 1080p-scaled screen
	constexpr float CreditsSkipAfter = 1.0f;   // s before a key may close it
}

void UKochCreditsWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);

	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;
	UBorder* Back = WidgetTree->ConstructWidget<UBorder>();
	Back->SetBrush(KochUI::Brush(KochUI::Charcoal));
	UCanvasPanelSlot* BackSlot = Canvas->AddChildToCanvas(Back);
	BackSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
	BackSlot->SetOffsets(FMargin(0.0f));

	Roll = WidgetTree->ConstructWidget<UVerticalBox>();
	UCanvasPanelSlot* RollSlot = Canvas->AddChildToCanvas(Roll);
	RollSlot->SetAnchors(FAnchors(0.5f, 0.0f));
	RollSlot->SetAlignment(FVector2D(0.5, 0.0));
	RollSlot->SetAutoSize(true);
	Roll->SetRenderTranslation(FVector2D(0.0, CreditsStartY));

	UTextBlock* Brand = KochUI::MakeText(WidgetTree, LOCTEXT("Brand", "KOCH"), KochUI::Font("Black", 96, 420), KochUI::Text, false);
	Brand->SetJustification(ETextJustify::Center);
	Roll->AddChildToVerticalBox(Brand)->SetHorizontalAlignment(HAlign_Center);
	AddHeading(LOCTEXT("Chapter", "PROLOGUE"));
	AddGap(90.0f);

	// team: AGENTS.md roles (R1-R4)
	AddHeading(LOCTEXT("Team", "TEAM"));
	AddEntry(LOCTEXT("Lead", "Team leader"), LOCTEXT("LeadName", "Isa"));
	AddEntry(LOCTEXT("R1", "World and map"), LOCTEXT("R1Name", "Transcendentalism"));
	AddEntry(LOCTEXT("R2", "Characters and animation"), LOCTEXT("R2Name", "Azamat"));
	AddEntry(LOCTEXT("R3", "Gameplay and combat"), LOCTEXT("R3Name", "Ulukbek"));
	AddEntry(LOCTEXT("R4", "Narrative, UI and integration"), LOCTEXT("R4Name", "Eldiyar"));
	AddEntry(LOCTEXT("Story", "Story"), LOCTEXT("StoryName", "KOCH-SIMULATOR team"));
	AddGap(70.0f);

	AddHeading(LOCTEXT("BuiltWith", "BUILT WITH"));
	AddEntry(LOCTEXT("Engine", "Unreal Engine 5.8"), LOCTEXT("Epic", "Epic Games"));
	AddEntry(LOCTEXT("MetaHuman", "MetaHuman"), LOCTEXT("Epic2", "Epic Games"));
	AddEntry(LOCTEXT("Lyra", "Lyra Starter Game animations"), LOCTEXT("Epic3", "Epic Games"));
	AddEntry(LOCTEXT("Ink", "ink narrative scripting language (MIT)"), LOCTEXT("Inkle", "inkle"));
	AddEntry(LOCTEXT("Inkpot", "Inkpot, ink for Unreal (MIT)"), LOCTEXT("ChineseRoom", "The Chinese Room"));
	AddEntry(LOCTEXT("Bus", "City bus model (CC0)"), LOCTEXT("Grab3D", "Grab3D"));
	AddEntry(LOCTEXT("Surfaces", "Surface textures (CC0)"), LOCTEXT("PolyHaven", "Poly Haven"));
	AddEntry(LOCTEXT("FPArms", "First Person Rifle Animation"), LOCTEXT("XidePunk", "xidePunk Studio"));
	AddEntry(LOCTEXT("HookModel", "Hook enforcer model (CC-BY 4.0)"), LOCTEXT("Muddy", "muddyriversoff"));
	AddEntry(LOCTEXT("AKModel", "AK-47 model (CC-BY-NC 4.0)"), LOCTEXT("Lokeig", "lokeig"));
	AddEntry(LOCTEXT("Map", "Map data"), LOCTEXT("OSM", "OpenStreetMap contributors (ODbL)"));
	AddEntry(LOCTEXT("Music", "Music and sound effects"), LOCTEXT("MusicBy", "synthesized for the game"));
	AddEntry(LOCTEXT("Assets", "Other third-party models, textures and sounds"), LOCTEXT("AssetsList", "Fab and Quixel creators, Epic Games samples (see docs/reference licences)"));
	AddGap(90.0f);

	UTextBlock* Thanks = KochUI::MakeText(WidgetTree, LOCTEXT("Thanks", "Thank you for playing."), KochUI::Font("Light", 26), KochUI::Text, false);
	Thanks->SetJustification(ETextJustify::Center);
	Roll->AddChildToVerticalBox(Thanks)->SetHorizontalAlignment(HAlign_Center);

	UTextBlock* Hint = KochUI::MakeText(WidgetTree, LOCTEXT("Hint", "PRESS ANY KEY TO CLOSE"), KochUI::Font("BoldCondensed", 14, 350), KochUI::TextDim, false);
	UCanvasPanelSlot* HintSlot = Canvas->AddChildToCanvas(Hint);
	HintSlot->SetAnchors(FAnchors(1.0f, 1.0f));
	HintSlot->SetAlignment(FVector2D(1.0, 1.0));
	HintSlot->SetPosition(FVector2D(-48.0, -36.0));
	HintSlot->SetAutoSize(true);
}

void UKochCreditsWidget::AddHeading(const FText& Text)
{
	UTextBlock* Heading = KochUI::MakeText(WidgetTree, Text, KochUI::Font("BoldCondensed", 20, 450), KochUI::Amber, false);
	Heading->SetJustification(ETextJustify::Center);
	Roll->AddChildToVerticalBox(Heading)->SetHorizontalAlignment(HAlign_Center);
	AddGap(14.0f);
}

void UKochCreditsWidget::AddEntry(const FText& Role, const FText& Name)
{
	UTextBlock* RoleText = KochUI::MakeText(WidgetTree, Role, KochUI::Font("Regular", 15), KochUI::TextDim, false);
	RoleText->SetJustification(ETextJustify::Center);
	Roll->AddChildToVerticalBox(RoleText)->SetHorizontalAlignment(HAlign_Center);
	UTextBlock* NameText = KochUI::MakeText(WidgetTree, Name, KochUI::Font("Medium", 24), KochUI::Text, false);
	NameText->SetJustification(ETextJustify::Center);
	Roll->AddChildToVerticalBox(NameText)->SetHorizontalAlignment(HAlign_Center);
	AddGap(18.0f);
}

void UKochCreditsWidget::AddGap(float Height)
{
	USizeBox* Gap = WidgetTree->ConstructWidget<USizeBox>();
	Gap->SetHeightOverride(Height);
	Roll->AddChildToVerticalBox(Gap);
}

void UKochCreditsWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Elapsed += InDeltaTime;
	const float Y = CreditsStartY - CreditsSpeed * Elapsed;
	Roll->SetRenderTranslation(FVector2D(0.0, Y));
	// done when the last line has left the top of the screen
	const float RollHeight = Roll->GetDesiredSize().Y;
	if (RollHeight > 0.0f && Y < -RollHeight)
	{
		Finish();
	}
}

void UKochCreditsWidget::Finish()
{
	if (!bFinished)
	{
		bFinished = true;
		OnFinished.Broadcast();
	}
}

FReply UKochCreditsWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (!InKeyEvent.IsRepeat() && Elapsed >= CreditsSkipAfter)
	{
		Finish();
	}
	return FReply::Handled();
}

FReply UKochCreditsWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (Elapsed >= CreditsSkipAfter)
	{
		Finish();
	}
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
