// Loading screen between maps (menu -> campus and back): a full-screen location still (the chapter's save thumbnail
// when continuing, else a key-art shot), its place caption, a controls tip and a spinner, shown by the engine's movie
// player while the map loads. It renders off the game thread, so it is plain Slate; the still is a UTexture2D the
// subsystem keeps alive. Standalone and packaged games only; PIE map changes are not blocking. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Brushes/SlateColorBrush.h"
#include "Styling/SlateBrush.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Widgets/SCompoundWidget.h"
#include "KochLoadingScreen.generated.h"

class UTexture2D;

class SKochLoadingScreen : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKochLoadingScreen) {}
		SLATE_ARGUMENT(FText, Tip)
		/** Place name above the tip; empty = none. */
		SLATE_ARGUMENT(FText, Caption)
		/** Full-screen still; null = the plain dark plate. The caller keeps it alive while the screen shows. */
		SLATE_ARGUMENT(UTexture2D*, Image)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Seconds since the screen appeared. Video capture sets CaptureClock per rendered frame (>= 0); else real time. */
	static double CaptureClock;

private:
	double Elapsed() const;
	TOptional<FSlateRenderTransform> GetPhotoTransform() const;
	FSlateColor GetDotColor(int32 Index) const;
	FMargin GetSweepPadding() const;

	double StartTime = 0.0;
	FSlateColorBrush BackBrush = FSlateColorBrush(FLinearColor(FColor(12, 12, 14)));
	FSlateColorBrush AmberBrush = FSlateColorBrush(FLinearColor(FColor(255, 176, 0)));
	FSlateColorBrush DimBrush = FSlateColorBrush(FLinearColor(0.0f, 0.0f, 0.0f, 0.35f));
	FSlateColorBrush BandBrush = FSlateColorBrush(FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
	FSlateColorBrush RailBrush = FSlateColorBrush(FLinearColor(1.0f, 0.69f, 0.0f, 0.22f));
	FSlateBrush ImageBrush;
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

	/** A key-art still (Scripts/Unreal/story/import_loading_images.py), rotating; null if none is imported. */
	UTexture2D* PickKeyArt();

	/** The still on screen: held here so GC during the map load cannot free it. */
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> ShownImage;

	FDelegateHandle PreLoadMapHandle;
	int32 NextTip = 0;
	int32 NextImage = 0;
};
