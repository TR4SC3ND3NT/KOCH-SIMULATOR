// Video capture for the run video (Scripts/Unreal/story/record_run.ps1): with -capturevideo every rendered frame is
// saved as a PNG through the engine's screenshot path WITH the UI (menus, HUD, subtitles, letterbox, credits), which
// -dumpmovie leaves out. Use with -benchmark -fps=30 for an exact clock. Survives map loads (game instance). Not built
// into Shipping. Owner: R4 (tools).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "KochFrameCapture.generated.h"

UCLASS()
class KOCHSIMULATOR_API UKochFrameCaptureSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** The movie-player loading screen never reaches the viewport: render the same Slate widget with the engine's
	 *  widget renderer and add it as Seconds of frames to the sequence. */
	void CaptureWidget(const TSharedRef<class SWidget>& Widget, float Seconds);

private:
	bool Tick(float DeltaSeconds);

	FTSTicker::FDelegateHandle TickHandle;
	FString Folder;
	int32 FrameIndex = 0;
};
