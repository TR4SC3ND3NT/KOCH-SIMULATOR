// See KochVictoryWidget.h.

#include "UI/KochVictoryWidget.h"
#include "UI/KochUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

#define LOCTEXT_NAMESPACE "KochVictory"

namespace
{
	constexpr float VictorySeconds = 5.0f;
	constexpr float VictoryFade = 0.9f;
	constexpr int32 VictoryZOrder = 40;      // above the HUD, below the cutscene bars (46)
}

void UKochVictoryWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetVisibility(ESlateVisibility::HitTestInvisible);
	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;
	Band = WidgetTree->ConstructWidget<UBorder>();
	Band->SetBrush(KochUI::Brush(FLinearColor(0.0f, 0.0f, 0.0f, 0.72f)));
	Band->SetHorizontalAlignment(HAlign_Center);
	Band->SetVerticalAlignment(VAlign_Center);
	UCanvasPanelSlot* BandSlot = Canvas->AddChildToCanvas(Band);
	BandSlot->SetAnchors(FAnchors(0.0f, 0.5f, 1.0f, 0.5f));
	BandSlot->SetAlignment(FVector2D(0.0, 0.5));
	BandSlot->SetOffsets(FMargin(0.0f, 0.0f, 0.0f, 230.0f));
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	Band->SetContent(Column);
	Line = KochUI::MakeText(WidgetTree, LOCTEXT("PutDown", "PUT DOWN"), KochUI::Font("Black", 74, 300), KochUI::Amber);
	Name = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 26, 500), KochUI::Text);
	Column->AddChildToVerticalBox(Name)->SetHorizontalAlignment(HAlign_Center);
	Column->AddChildToVerticalBox(Line)->SetHorizontalAlignment(HAlign_Center);
	SetRenderOpacity(0.0f);
}

void UKochVictoryWidget::Show(const FText& BossName)
{
	Name->SetText(BossName.ToUpper());
	StartTime = FPlatformTime::Seconds();
	AddToViewport(VictoryZOrder);
	if (USoundBase* Sting = LoadObject<USoundBase>(nullptr, TEXT("/Game/KochSimulator/Audio/Music/S_Sting_Resolve.S_Sting_Resolve"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UGameplayStatics::PlaySound2D(this, Sting);
	}
}

void UKochVictoryWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	const float T = static_cast<float>(FPlatformTime::Seconds() - StartTime);
	if (T >= VictorySeconds)
	{
		RemoveFromParent();
		return;
	}
	SetRenderOpacity(FMath::SmoothStep(0.0f, 1.0f, T / VictoryFade) * FMath::SmoothStep(0.0f, 1.0f, (VictorySeconds - T) / VictoryFade));
	Line->SetRenderScale(FVector2D(1.0 + 0.018 * T)); // barely moving: it settles on the moment
}

#undef LOCTEXT_NAMESPACE
