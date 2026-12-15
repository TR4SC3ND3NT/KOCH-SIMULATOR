// See KochWaypointWidget.h. Screen projection with APlayerController::ProjectWorldLocationToScreen; behind the camera
// the point is mirrored and pushed to the edge so the marker still says which way to turn.

#include "UI/KochWaypointWidget.h"
#include "UI/KochUIStyle.h"
#include "World/KochCheckpointSubsystem.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarKochWaypoint(
		TEXT("koch.Waypoint"), 1,
		TEXT("1 = HUD marker over the next route checkpoint; 0 = hidden."),
		ECVF_Default);

	constexpr float KochWaypointRefresh = 0.5f;   // s between goal look-ups (the goal changes only at checkpoints)
	constexpr float KochWaypointEdge = 60.0f;     // slate units kept from the screen edge
	constexpr float KochWaypointFadeNear = 800.0f; // cm: fully faded at this distance
	constexpr float KochWaypointFadeFar = 2000.0f; // cm: fully shown beyond this
}

void UKochWaypointWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetVisibility(ESlateVisibility::HitTestInvisible);

	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	USizeBox* Diamond = WidgetTree->ConstructWidget<USizeBox>();
	Diamond->SetWidthOverride(14.0f);
	Diamond->SetHeightOverride(14.0f);
	UBorder* Fill = WidgetTree->ConstructWidget<UBorder>();
	Fill->SetBrush(KochUI::Brush(KochUI::Amber, 2.0f));
	Diamond->SetContent(Fill);
	Diamond->SetRenderTransformAngle(45.0f);
	Column->AddChildToVerticalBox(Diamond)->SetHorizontalAlignment(HAlign_Center);
	DistanceText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("BoldCondensed", 13, 200), KochUI::Text);
	DistanceText->SetJustification(ETextJustify::Center);
	Column->AddChildToVerticalBox(DistanceText)->SetPadding(FMargin(0.0f, 6.0f, 0.0f, 0.0f));

	MarkerSlot = Canvas->AddChildToCanvas(Column);
	MarkerSlot->SetAutoSize(true);
	MarkerSlot->SetAlignment(FVector2D(0.5, 0.2));
	Marker = Column;
	Marker->SetRenderOpacity(0.0f);
}

void UKochWaypointWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	APlayerController* PC = GetOwningPlayer();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn || CVarKochWaypoint.GetValueOnGameThread() == 0)
	{
		Marker->SetRenderOpacity(0.0f);
		return;
	}
	RefreshIn -= InDeltaTime;
	if (RefreshIn <= 0.0f)
	{
		RefreshIn = KochWaypointRefresh;
		UKochCheckpointSubsystem* Checkpoints = UKochCheckpointSubsystem::Get(this);
		bHasGoal = Checkpoints && Checkpoints->GetNextWaypoint(Goal);
	}
	if (!bHasGoal)
	{
		Marker->SetRenderOpacity(0.0f);
		return;
	}

	const float Distance = FVector::Dist(Pawn->GetActorLocation(), Goal);
	const int32 Metres = FMath::RoundToInt(Distance / 100.0f);
	if (Metres != ShownMetres)
	{
		ShownMetres = Metres;
		DistanceText->SetText(FText::Format(NSLOCTEXT("KochWaypoint", "Metres", "{0} m"), FText::AsNumber(Metres)));
	}

	// project in viewport pixels, then into this widget's slate units
	const float Scale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(this), 0.01f);
	const FVector2D Size = UWidgetLayoutLibrary::GetViewportSize(this) / Scale;
	FVector CameraLocation;
	FRotator CameraRotation;
	PC->GetPlayerViewPoint(CameraLocation, CameraRotation);
	const bool bBehind = FVector::DotProduct(Goal - CameraLocation, CameraRotation.Vector()) < 0.0f;
	FVector2D Screen;
	if (!PC->ProjectWorldLocationToScreen(Goal + FVector(0.0, 0.0, 120.0), Screen, true))
	{
		Screen = FVector2D(0.5, 0.5) * Size * Scale;
	}
	Screen /= Scale;
	const FVector2D Centre = Size * 0.5;
	if (bBehind)
	{
		Screen = Centre - (Screen - Centre); // mirrored: it points the way to turn
		Screen.Y = Size.Y - KochWaypointEdge;
	}
	Screen.X = FMath::Clamp(Screen.X, KochWaypointEdge, Size.X - KochWaypointEdge);
	Screen.Y = FMath::Clamp(Screen.Y, KochWaypointEdge, Size.Y - KochWaypointEdge);
	MarkerSlot->SetPosition(Screen);
	Marker->SetRenderOpacity(0.85f * FMath::Clamp((Distance - KochWaypointFadeNear) / (KochWaypointFadeFar - KochWaypointFadeNear), 0.0f, 1.0f));
}
