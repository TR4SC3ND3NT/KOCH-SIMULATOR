// Loading screen between maps (menu -> campus and back): KOCH wordmark, a controls tip and a spinner, shown by the
// engine's movie player while the map loads (it renders off the game thread, so it is plain Slate, no UObjects).
// Standalone and packaged games only; PIE map changes are not blocking. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Brushes/SlateColorBrush.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Widgets/SCompoundWidget.h"
#include "KochLoadingScreen.generated.h"

class SKochLoadingScreen : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKochLoadingScreen) {}
		SLATE_ARGUMENT(FText, Tip)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FSlateColorBrush BackBrush = FSlateColorBrush(FLinearColor(FColor(12, 12, 14)));
	FSlateColorBrush AmberBrush = FSlateColorBrush(FLinearColor(FColor(255, 176, 0)));
};

UCLASS()
class KOCHSIMULATOR_API UKochLoadingScreenSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	void HandlePreLoadMap(const FString& MapName);

	FDelegateHandle PreLoadMapHandle;
	int32 NextTip = 0;
};
