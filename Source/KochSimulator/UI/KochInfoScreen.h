// KOCH in-world screen: a freestanding kiosk (or a wall panel) showing cycling notices and the site security status,
// which goes red and blinks on alarm (UKochAlertSubsystem). The widget component redraws only on changes.
// Placed by Scripts/Unreal/story/place_story_props.py; notices are TODO_LORE. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AI/KochAlertSubsystem.h"
#include "KochInfoScreen.generated.h"

class UStaticMeshComponent;
class UStaticMesh;
class UWidgetComponent;

UCLASS()
class KOCHSIMULATOR_API AKochInfoScreen : public AActor
{
	GENERATED_BODY()

public:
	AKochInfoScreen();

	/** Top-right label, e.g. the department. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Koch|Screen")
	FText Department;

	/** Notices shown in turn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Koch|Screen", meta = (MultiLine = true))
	TArray<FText> Notices;

	/** Shown instead of the notices while the site is on alarm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Koch|Screen", meta = (MultiLine = true))
	FText AlarmNotice;

	/** Seconds per notice. */
	UPROPERTY(EditAnywhere, Category = "Koch|Screen", meta = (ClampMin = 2, Units = "s"))
	float CycleSeconds = 9.0f;

	/** Freestanding: a 120 cm pole under the screen; off: a wall panel centred on the actor. */
	UPROPERTY(EditAnywhere, Category = "Koch|Screen")
	bool bKiosk = true;

	/** Kiosks drop onto the ground below at BeginPlay (placement scripts only know rough heights). */
	UPROPERTY(EditAnywhere, Category = "Koch|Screen")
	bool bSnapToGround = true;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandleAlert(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel);

	void ShowNextNotice();
	void Blink();
	void Refresh();

	UPROPERTY(VisibleAnywhere, Category = "Koch|Screen")
	TObjectPtr<UStaticMeshComponent> Pole;

	UPROPERTY(VisibleAnywhere, Category = "Koch|Screen")
	TObjectPtr<UStaticMeshComponent> Bezel;

	UPROPERTY(VisibleAnywhere, Category = "Koch|Screen")
	TObjectPtr<UWidgetComponent> Screen;

	EKochAlertLevel Alert = EKochAlertLevel::Calm;
	int32 NoticeIndex = 0;
	bool bBlinkOn = true;
	FTimerHandle CycleTimer;
	FTimerHandle BlinkTimer;
};
