// HUD waypoint: a small amber diamond with the distance over the next route checkpoint
// (UKochCheckpointSubsystem::GetNextWaypoint), pinned to the screen edge when it is off screen or behind. The longer
// campus route needs it; it fades out close to the goal. Added by AShooterPlayerController, hidden in cutscenes.
// koch.Waypoint 0 hides it. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochWaypointWidget.generated.h"

class UCanvasPanelSlot;
class UTextBlock;
class UWidget;

UCLASS()
class KOCHSIMULATOR_API UKochWaypointWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	UPROPERTY()
	TObjectPtr<UWidget> Marker;

	UPROPERTY()
	TObjectPtr<UTextBlock> DistanceText;

	UPROPERTY()
	TObjectPtr<UCanvasPanelSlot> MarkerSlot;

	FVector Goal = FVector::ZeroVector;
	float RefreshIn = 0.0f;      // s until the goal is looked up again
	int32 ShownMetres = -1;
	bool bHasGoal = false;
};
