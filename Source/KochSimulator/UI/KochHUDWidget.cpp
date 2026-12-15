// See KochHUDWidget.h.

#include "UI/KochHUDWidget.h"
#include "UI/KochGameUserSettings.h"
#include "UI/KochUIStyle.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "KochHUD"

namespace
{
	constexpr float HudFadeStep = 1.0f / 30.0f;   // s; the fade timer only runs while something fades
	constexpr float HudLowHealth = 0.3f;          // fraction where the bar turns red
	constexpr float HudBossChipHold = 0.5f;       // s the boss damage trail waits
	constexpr float HudBossChipDrain = 0.6f;      // fraction per s the trail drains
	const FLinearColor HudSearchOrange(FColor(255, 122, 28));
	constexpr float HudMarkerLength = 10.0f;     // px, one stroke of the hit marker's X
	constexpr float HudMarkerThickness = 2.0f;   // px
	constexpr float HudMarkerOffset = 9.0f;      // px from the screen centre to each stroke's middle (the crosshair stays clear)

	UCanvasPanelSlot* HudPlace(UCanvasPanel* Canvas, UWidget* Widget, const FAnchors& Anchors, const FVector2D& Alignment, const FVector2D& Position)
	{
		UCanvasPanelSlot* PlaceSlot = Canvas->AddChildToCanvas(Widget);
		PlaceSlot->SetAnchors(Anchors);
		PlaceSlot->SetAlignment(Alignment);
		PlaceSlot->SetPosition(Position);
		PlaceSlot->SetAutoSize(true);
		return PlaceSlot;
	}

	FLinearColor HudAlertColor(EKochAlertLevel Level)
	{
		switch (Level)
		{
		case EKochAlertLevel::Suspicious: return KochUI::Amber;
		case EKochAlertLevel::Alarm: return KochUI::Danger;
		case EKochAlertLevel::Search: return HudSearchOrange;
		default: return KochUI::TextDim;
		}
	}
}

void UKochHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;

	// --- hit marker, screen centre (R3): the four strokes of an X around the crosshair, hidden until a round lands
	{
		UCanvasPanel* Marker = WidgetTree->ConstructWidget<UCanvasPanel>();
		for (int32 Index = 0; Index < 4; ++Index)
		{
			UBorder* Bar = WidgetTree->ConstructWidget<UBorder>();
			Bar->SetBrushColor(FLinearColor::White);
			UCanvasPanelSlot* BarSlot = Marker->AddChildToCanvas(Bar);
			const FVector2D Diagonal(Index % 2 == 0 ? 1.0 : -1.0, Index < 2 ? 1.0 : -1.0);
			BarSlot->SetAnchors(FAnchors(0.5f));
			BarSlot->SetAlignment(FVector2D(0.5, 0.5));
			BarSlot->SetSize(FVector2D(HudMarkerLength, HudMarkerThickness));
			BarSlot->SetPosition(Diagonal * HudMarkerOffset);
			// each stroke points away from the centre along its diagonal (screen y grows downward)
			Bar->SetRenderTransformAngle(Diagonal.X * Diagonal.Y > 0.0 ? 45.0f : -45.0f);
			HitMarkerBars.Add(Bar);
		}
		UCanvasPanelSlot* MarkerSlot = Canvas->AddChildToCanvas(Marker);
		MarkerSlot->SetAnchors(FAnchors(0.5f));
		MarkerSlot->SetAlignment(FVector2D(0.5, 0.5));
		MarkerSlot->SetSize(FVector2D(64.0, 64.0));
		Marker->SetVisibility(ESlateVisibility::HitTestInvisible);
		Marker->SetRenderOpacity(0.0f);
		HitMarker = Marker;
	}

	// Layout follows the team's CP4 UI mockup: alert top left, objective top centre, health bottom left, ammo bottom right.

	// --- objective, top centre: a dark plate with OBJECTIVE / text
	{
		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		Column->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, LOCTEXT("Objective", "OBJECTIVE"), KochUI::Font("BoldCondensed", 14, 300), KochUI::Amber));
		ObjectiveText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("Medium", 21), KochUI::Text);
		ObjectiveText->SetAutoWrapText(true);
		USizeBox* TextSize = WidgetTree->ConstructWidget<USizeBox>();
		TextSize->SetMaxDesiredWidth(560.0f);
		TextSize->SetContent(ObjectiveText);
		Column->AddChildToVerticalBox(TextSize)->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 0.0f));

		UBorder* Plate = WidgetTree->ConstructWidget<UBorder>();
		Plate->SetBrush(KochUI::Brush(KochUI::Plate, 6.0f));
		Plate->SetPadding(FMargin(20.0f, 10.0f, 24.0f, 12.0f));
		Plate->SetContent(Column);

		ObjectiveBlock = Plate;
		ObjectiveBlock->SetVisibility(ESlateVisibility::Collapsed);
		HudPlace(Canvas, Plate, FAnchors(0.5f, 0.0f), FVector2D(0.5, 0.0), FVector2D(0.0, 36.0));
	}

	// --- alert meter, top left: KOCH ALERT [####] CALM
	{
		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		UTextBlock* Label = KochUI::MakeText(WidgetTree, LOCTEXT("Security", "KOCH ALERT"), KochUI::Font("BoldCondensed", 13, 300), KochUI::TextDim);
		Column->AddChildToVerticalBox(Label);

		UHorizontalBox* Segments = WidgetTree->ConstructWidget<UHorizontalBox>();
		for (int32 Index = 0; Index < 4; ++Index)
		{
			UBorder* Segment = WidgetTree->ConstructWidget<UBorder>();
			Segment->SetBrush(KochUI::Brush(FLinearColor::White, 1.0f));
			USizeBox* SegmentSize = WidgetTree->ConstructWidget<USizeBox>();
			SegmentSize->SetWidthOverride(34.0f);
			SegmentSize->SetHeightOverride(5.0f);
			SegmentSize->SetContent(Segment);
			Segments->AddChildToHorizontalBox(SegmentSize)->SetPadding(FMargin(2.0f, 0.0f));
			AlertSegments.Add(Segment);
		}
		Column->AddChildToVerticalBox(Segments)->SetPadding(FMargin(-2.0f, 5.0f, 0.0f, 4.0f));

		AlertText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 16, 300), KochUI::TextDim);
		Column->AddChildToVerticalBox(AlertText);

		AlertBlock = Column;
		HudPlace(Canvas, Column, FAnchors(0.0f, 0.0f), FVector2D(0.0, 0.0), FVector2D(48.0, 40.0));
	}

	// --- subtitles, bottom centre: SPEAKER  line
	{
		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		SubtitleSpeaker = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 17, 200), KochUI::Amber);
		SubtitleSpeaker->SetJustification(ETextJustify::Center);
		Column->AddChildToVerticalBox(SubtitleSpeaker)->SetHorizontalAlignment(HAlign_Center);
		SubtitleLine = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("Regular", 22), KochUI::Text);
		SubtitleLine->SetJustification(ETextJustify::Center);
		SubtitleLine->SetWrapTextAt(880.0f);
		Column->AddChildToVerticalBox(SubtitleLine)->SetHorizontalAlignment(HAlign_Center);

		SubtitlePlate = WidgetTree->ConstructWidget<UBorder>();
		SubtitlePlate->SetBrush(KochUI::Brush(KochUI::Plate, 4.0f));
		SubtitlePlate->SetPadding(FMargin(22.0f, 10.0f));
		SubtitlePlate->SetContent(Column);
		SubtitlePlate->SetVisibility(ESlateVisibility::Collapsed);
		HudPlace(Canvas, SubtitlePlate, FAnchors(0.5f, 0.86f), FVector2D(0.5, 1.0), FVector2D::ZeroVector);
	}

	// --- health, bottom left
	{
		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		Column->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, LOCTEXT("Health", "HEALTH"), KochUI::Font("BoldCondensed", 13, 300), KochUI::TextDim))
			->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
		HealthBar = WidgetTree->ConstructWidget<UProgressBar>();
		FProgressBarStyle BarStyle;
		BarStyle.SetBackgroundImage(KochUI::Brush(FLinearColor(1.0f, 1.0f, 1.0f, 0.18f), 1.0f));
		BarStyle.SetFillImage(KochUI::Brush(FLinearColor::White, 1.0f));
		HealthBar->SetWidgetStyle(BarStyle);
		HealthBar->SetFillColorAndOpacity(KochUI::Text);
		HealthBar->SetPercent(1.0f);
		USizeBox* BarSize = WidgetTree->ConstructWidget<USizeBox>();
		BarSize->SetWidthOverride(280.0f);
		BarSize->SetHeightOverride(7.0f);
		BarSize->SetContent(HealthBar);
		Column->AddChildToVerticalBox(BarSize);
		HudPlace(Canvas, Column, FAnchors(0.0f, 1.0f), FVector2D(0.0, 1.0), FVector2D(48.0, -44.0));
	}

	// --- ammo, bottom right: 24 / 30
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		AmmoText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 44), KochUI::Text);
		Row->AddChildToHorizontalBox(AmmoText)->SetVerticalAlignment(VAlign_Bottom);
		MagazineText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 22), KochUI::TextDim);
		Row->AddChildToHorizontalBox(MagazineText)->SetPadding(FMargin(8.0f, 0.0f, 0.0f, 7.0f));
		Cast<UHorizontalBoxSlot>(MagazineText->Slot)->SetVerticalAlignment(VAlign_Bottom);
		AmmoBlock = Row;
		AmmoBlock->SetVisibility(ESlateVisibility::Collapsed);
		HudPlace(Canvas, Row, FAnchors(1.0f, 1.0f), FVector2D(1.0, 1.0), FVector2D(-48.0, -36.0));
	}

	// --- boss bar, top centre under the objective: NAME / chip + fill
	{
		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		BossNameText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 18, 250), KochUI::Text);
		Column->AddChildToVerticalBox(BossNameText)->SetHorizontalAlignment(HAlign_Center);

		FProgressBarStyle BarStyle;
		BarStyle.SetBackgroundImage(KochUI::Brush(FLinearColor(0.0f, 0.0f, 0.0f, 0.55f), 1.0f));
		BarStyle.SetFillImage(KochUI::Brush(FLinearColor::White, 1.0f));
		FProgressBarStyle ChipStyle = BarStyle;
		ChipStyle.SetBackgroundImage(KochUI::Brush(FLinearColor::Transparent));

		UOverlay* Bars = WidgetTree->ConstructWidget<UOverlay>();
		BossChipBar = WidgetTree->ConstructWidget<UProgressBar>();
		BossChipBar->SetWidgetStyle(BarStyle);
		BossChipBar->SetFillColorAndOpacity(FLinearColor(1.0f, 0.9f, 0.8f, 0.75f));
		Bars->AddChildToOverlay(BossChipBar);
		BossBar = WidgetTree->ConstructWidget<UProgressBar>();
		BossBar->SetWidgetStyle(ChipStyle);
		BossBar->SetFillColorAndOpacity(KochUI::Danger);
		Bars->AddChildToOverlay(BossBar);

		USizeBox* BarSize = WidgetTree->ConstructWidget<USizeBox>();
		BarSize->SetWidthOverride(620.0f);
		BarSize->SetHeightOverride(10.0f);
		BarSize->SetContent(Bars);
		Column->AddChildToVerticalBox(BarSize)->SetPadding(FMargin(0.0f, 6.0f, 0.0f, 0.0f));

		BossBlock = Column;
		BossBlock->SetVisibility(ESlateVisibility::Collapsed);
		HudPlace(Canvas, Column, FAnchors(0.5f, 0.0f), FVector2D(0.5, 0.0), FVector2D(0.0, 150.0));
	}

	// --- death screen
	{
		DeathPlate = WidgetTree->ConstructWidget<UBorder>();
		DeathPlate->SetBrush(KochUI::Brush(FLinearColor(0.06f, 0.0f, 0.0f, 0.72f)));
		DeathPlate->SetHorizontalAlignment(HAlign_Center);
		DeathPlate->SetVerticalAlignment(VAlign_Center);
		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		UTextBlock* Title = KochUI::MakeText(WidgetTree, LOCTEXT("Died", "YOU DIED"), KochUI::Font("Black", 72, 500), KochUI::Danger);
		Title->SetJustification(ETextJustify::Center);
		Column->AddChildToVerticalBox(Title)->SetHorizontalAlignment(HAlign_Center);
		DeathCause = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("Medium", 20), KochUI::Text);
		DeathCause->SetJustification(ETextJustify::Center);
		Column->AddChildToVerticalBox(DeathCause)->SetHorizontalAlignment(HAlign_Center);
		DeathPlate->SetContent(Column);
		DeathPlate->SetVisibility(ESlateVisibility::Collapsed);
		UCanvasPanelSlot* DeathSlot = Canvas->AddChildToCanvas(DeathPlate);
		DeathSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
		DeathSlot->SetOffsets(FMargin(0.0f));
	}

	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UKochHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->OnObjectiveChanged.AddUniqueDynamic(this, &UKochHUDWidget::HandleObjective);
		Narrative->OnSubtitle.AddUniqueDynamic(this, &UKochHUDWidget::HandleSubtitle);
		Narrative->OnBossHealthChanged.AddUniqueDynamic(this, &UKochHUDWidget::HandleBossHealth);
		if (!Narrative->GetObjective().IsEmpty())
		{
			HandleObjective(Narrative->GetObjective());
		}
	}
	if (UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this))
	{
		Alert->OnAlertChanged.AddUniqueDynamic(this, &UKochHUDWidget::HandleAlert);
		ShowAlert(Alert->GetAlertLevel());
	}
	else
	{
		AlertBlock->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UKochHUDWidget::NativeDestruct()
{
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->OnObjectiveChanged.RemoveDynamic(this, &UKochHUDWidget::HandleObjective);
		Narrative->OnSubtitle.RemoveDynamic(this, &UKochHUDWidget::HandleSubtitle);
		Narrative->OnBossHealthChanged.RemoveDynamic(this, &UKochHUDWidget::HandleBossHealth);
	}
	if (UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this))
	{
		Alert->OnAlertChanged.RemoveDynamic(this, &UKochHUDWidget::HandleAlert);
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearAllTimersForObject(this);
	}
	Super::NativeDestruct();
}

void UKochHUDWidget::HandleObjective(const FText& Objective)
{
	if (Objective.IsEmpty())
	{
		ObjectiveBlock->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	ObjectiveText->SetText(Objective);
	ObjectiveBlock->SetVisibility(ESlateVisibility::HitTestInvisible);
	Fade(ObjectiveBlock, 0.0f, 1.0f, 0.8f);
}

void UKochHUDWidget::HandleSubtitle(const FText& Speaker, const FText& Line, float Seconds)
{
	if (!UKochGameUserSettings::Get()->GetSubtitlesEnabled())
	{
		return;
	}
	// subtitle size setting: small / medium / large
	static const int32 LineSizes[] = { 18, 22, 28 };
	static const int32 SpeakerSizes[] = { 15, 17, 21 };
	const int32 Size = UKochGameUserSettings::Get()->GetSubtitleSize();
	SubtitleLine->SetFont(KochUI::Font("Regular", LineSizes[Size]));
	SubtitleSpeaker->SetFont(KochUI::Font("BoldCondensed", SpeakerSizes[Size], 200));
	SubtitleSpeaker->SetText(Speaker);
	SubtitleSpeaker->SetVisibility(Speaker.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	SubtitleLine->SetText(Line);
	SubtitlePlate->SetVisibility(ESlateVisibility::HitTestInvisible);
	SubtitlePlate->SetRenderOpacity(1.0f);
	GetWorld()->GetTimerManager().SetTimer(SubtitleTimer, this, &UKochHUDWidget::HideSubtitle, FMath::Max(Seconds, 0.5f), false);
}

void UKochHUDWidget::HandleBossHealth(const FText& BossName, float Fraction)
{
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (Fraction < 0.0f)
	{
		HideBoss();
		return;
	}
	Timers.ClearTimer(BossHideTimer);
	if (BossBlock->GetVisibility() == ESlateVisibility::Collapsed)
	{
		// a new fight: the bar fills in from the current value
		BossChip = Fraction;
		BossBlock->SetVisibility(ESlateVisibility::HitTestInvisible);
		Fade(BossBlock, 0.0f, 1.0f, 0.6f);
	}
	BossNameText->SetText(BossName);
	BossFraction = Fraction;
	BossBar->SetPercent(Fraction);
	if (BossChip > Fraction)
	{
		BossChipHold = HudBossChipHold;
		if (!Timers.IsTimerActive(BossChipTimer))
		{
			Timers.SetTimer(BossChipTimer, this, &UKochHUDWidget::StepBossChip, HudFadeStep, true);
		}
	}
	else
	{
		BossChip = Fraction; // healing: no trail
	}
	BossChipBar->SetPercent(BossChip);
	if (Fraction <= 0.0f)
	{
		Timers.SetTimer(BossHideTimer, this, &UKochHUDWidget::HideBoss, 3.0f, false);
	}
}

void UKochHUDWidget::StepBossChip()
{
	if (BossChipHold > 0.0f)
	{
		BossChipHold -= HudFadeStep;
		return;
	}
	BossChip = FMath::Max(BossFraction, BossChip - HudBossChipDrain * HudFadeStep);
	BossChipBar->SetPercent(BossChip);
	if (BossChip <= BossFraction)
	{
		GetWorld()->GetTimerManager().ClearTimer(BossChipTimer);
	}
}

void UKochHUDWidget::HideBoss()
{
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.ClearTimer(BossChipTimer);
	Timers.ClearTimer(BossHideTimer);
	BossBlock->SetVisibility(ESlateVisibility::Collapsed);
}

void UKochHUDWidget::HideSubtitle()
{
	SubtitlePlate->SetVisibility(ESlateVisibility::Collapsed);
}

void UKochHUDWidget::HandleAlert(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel)
{
	ShowAlert(NewLevel);
	Fade(AlertBlock, 0.3f, 1.0f, 0.4f);
}

void UKochHUDWidget::ShowAlert(EKochAlertLevel Level)
{
	static const FText Names[] =
	{
		LOCTEXT("Calm", "CALM"),
		LOCTEXT("Suspicious", "SUSPICIOUS"),
		LOCTEXT("Alarm", "ALARM"),
		LOCTEXT("Search", "SEARCHING"),
	};
	// segments lit by severity: Calm 1, Suspicious 2, Search 3, Alarm 4
	static const int32 Lit[] = { 1, 2, 4, 3 };
	const int32 LevelIndex = FMath::Clamp(int32(Level), 0, 3);
	const FLinearColor Color = HudAlertColor(Level);

	AlertText->SetText(Names[LevelIndex]);
	AlertText->SetColorAndOpacity(FSlateColor(Color));
	for (int32 Index = 0; Index < AlertSegments.Num(); ++Index)
	{
		AlertSegments[Index]->SetBrushColor(Index < Lit[LevelIndex] ? Color : FLinearColor(1.0f, 1.0f, 1.0f, 0.15f));
	}
	AlertBlock->SetVisibility(ESlateVisibility::HitTestInvisible);

	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (Level == EKochAlertLevel::Alarm)
	{
		Timers.SetTimer(AlarmBlinkTimer, this, &UKochHUDWidget::BlinkAlarm, 0.45f, true);
	}
	else
	{
		Timers.ClearTimer(AlarmBlinkTimer);
		AlertText->SetRenderOpacity(1.0f);
	}
}

void UKochHUDWidget::BlinkAlarm()
{
	AlertText->SetRenderOpacity(AlertText->GetRenderOpacity() > 0.6f ? 0.35f : 1.0f);
}

void UKochHUDWidget::SetHealth(float LifePercent)
{
	LifePercent = FMath::Clamp(LifePercent, 0.0f, 1.0f);
	HealthBar->SetPercent(LifePercent);
	HealthBar->SetFillColorAndOpacity(LifePercent <= HudLowHealth ? KochUI::Danger : KochUI::Text);
	if (LifePercent < LastHealth - UE_KINDA_SMALL_NUMBER)
	{
		Fade(HealthBar, 0.25f, 1.0f, 0.35f);
	}
	LastHealth = LifePercent;
}

void UKochHUDWidget::SetAmmo(int32 MagazineSize, int32 Bullets)
{
	if (MagazineSize <= 0)
	{
		AmmoBlock->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	AmmoBlock->SetVisibility(ESlateVisibility::HitTestInvisible);
	AmmoText->SetText(FText::AsNumber(Bullets));
	// last quarter of the magazine in amber, empty in red: a reload cue without a prompt
	AmmoText->SetColorAndOpacity(FSlateColor(Bullets == 0 ? KochUI::Danger : (Bullets * 4 <= MagazineSize ? KochUI::Amber : KochUI::Text)));
	MagazineText->SetText(FText::Format(LOCTEXT("MagFmt", "/ {0}"), FText::AsNumber(MagazineSize)));
}

void UKochHUDWidget::ShowDeath(const FText& Cause)
{
	if (bDeathShown)
	{
		return;
	}
	bDeathShown = true;
	DeathCause->SetText(Cause);
	DeathPlate->SetVisibility(ESlateVisibility::HitTestInvisible);
	Fade(DeathPlate, 0.0f, 1.0f, 1.2f);
	SubtitlePlate->SetVisibility(ESlateVisibility::Collapsed);
}

void UKochHUDWidget::HideDeath()
{
	bDeathShown = false;
	DeathPlate->SetVisibility(ESlateVisibility::Collapsed);
}

void UKochHUDWidget::ShowHitMarker(bool bKill)
{
	if (!HitMarker)
	{
		return;
	}
	const FLinearColor Color = bKill ? KochUI::Danger : FLinearColor(1.0f, 1.0f, 1.0f, 0.9f);
	for (UBorder* Bar : HitMarkerBars)
	{
		Bar->SetBrushColor(Color);
	}
	HitMarker->SetRenderScale(FVector2D(bKill ? 1.4f : 1.0f));
	Fade(HitMarker, 1.0f, 0.0f, bKill ? 0.45f : 0.2f);
}

void UKochHUDWidget::Fade(UWidget* Widget, float From, float To, float Seconds)
{
	if (!Widget)
	{
		return;
	}
	Fades.RemoveAll([Widget](const FFade& Existing) { return Existing.Widget == Widget; });
	Widget->SetRenderOpacity(From);
	Fades.Add({ Widget, From, To, FMath::Max(Seconds, 0.01f), 0.0f });
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (!Timers.IsTimerActive(FadeTimer))
	{
		Timers.SetTimer(FadeTimer, this, &UKochHUDWidget::StepFades, HudFadeStep, true);
	}
}

void UKochHUDWidget::StepFades()
{
	for (int32 Index = Fades.Num() - 1; Index >= 0; --Index)
	{
		FFade& Entry = Fades[Index];
		UWidget* Widget = Entry.Widget.Get();
		if (!Widget)
		{
			Fades.RemoveAtSwap(Index);
			continue;
		}
		Entry.Elapsed += HudFadeStep;
		const float Alpha = FMath::Clamp(Entry.Elapsed / Entry.Duration, 0.0f, 1.0f);
		Widget->SetRenderOpacity(FMath::Lerp(Entry.From, Entry.To, FMath::InterpEaseOut(0.0f, 1.0f, Alpha, 2.0f)));
		if (Alpha >= 1.0f)
		{
			Fades.RemoveAtSwap(Index);
		}
	}
	if (Fades.IsEmpty())
	{
		GetWorld()->GetTimerManager().ClearTimer(FadeTimer);
	}
}

#undef LOCTEXT_NAMESPACE
