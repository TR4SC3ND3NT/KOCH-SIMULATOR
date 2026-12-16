// See KochFrameCapture.h. One FScreenshotRequest per tick (bShowUI = true): the viewport writes it when it draws.

#include "UI/KochFrameCapture.h"
#include "UI/KochLoadingScreen.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "ContentStreaming.h"
#include "UObject/UObjectGlobals.h"
#include "TextureResource.h"
#include "KochSimulator.h"

bool UKochFrameCaptureSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return FParse::Param(FCommandLine::Get(), TEXT("capturevideo"));
#endif
}

void UKochFrameCaptureSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (!FParse::Value(FCommandLine::Get(), TEXT("capturefolder="), Folder))
	{
		Folder = FPaths::ProjectSavedDir() / TEXT("VideoFrames");
	}
	IFileManager::Get().MakeDirectory(*Folder, true);
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UKochFrameCaptureSubsystem::Tick));
	UE_LOG(LogKochSimulator, Display, TEXT("Frame capture with UI into %s"), *Folder);
}

void UKochFrameCaptureSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	Super::Deinitialize();
}

bool UKochFrameCaptureSubsystem::Tick(float DeltaSeconds)
{
	// numbered by tick: the encoder reads them in order; a skipped draw (map load) just leaves a gap
	FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("%s/Frame_%06d.png"), *Folder, FrameIndex++), true, false);
	return true;
}

void UKochFrameCaptureSubsystem::CaptureWidget(const TSharedRef<SWidget>& Widget, float Seconds)
{
	FVector2D Size(1280.0, 720.0);
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->GetViewportSize(Size);
	}
	if (Size.X < 16.0 || Size.Y < 16.0)
	{
		// the first map load comes before the window has a size: use the requested resolution
		int32 ResX = 1280, ResY = 720;
		FParse::Value(FCommandLine::Get(), TEXT("ResX="), ResX);
		FParse::Value(FCommandLine::Get(), TEXT("ResY="), ResY);
		Size = FVector2D(FMath::Max(ResX, 16), FMath::Max(ResY, 16));
	}
	FWidgetRenderer Renderer(true, true);
	UTextureRenderTarget2D* Target = FWidgetRenderer::CreateTargetFor(Size, TF_Bilinear, true);
	if (!Target)
	{
		return;
	}
	// the still must be on the GPU before the picture: finish loads and streaming, then draw a few passes (layout,
	// image resource, the picture)
	FlushAsyncLoading();
	IStreamingManager::Get().StreamAllResources(2.0f);
	FlushRenderingCommands();
	for (int32 Pass = 0; Pass < 3; ++Pass)
	{
		Renderer.DrawWidget(Target, Widget, Size, 0.016f);
		FlushRenderingCommands();
	}
	FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
	if (!Resource)
	{
		return;
	}
	// every frame drawn on its own clock (photo push-in, pulsing dots, sweeping bar), 30 fps like the run
	const int32 Count = FMath::Max(1, FMath::RoundToInt(Seconds * 30.0f));
	TArray<FColor> Pixels;
	TArray64<uint8> Png;
	int32 Written = 0;
	for (int32 i = 0; i < Count; ++i)
	{
		SKochLoadingScreen::CaptureClock = i / 30.0;
		Renderer.DrawWidget(Target, Widget, Size, 1.0f / 30.0f);
		FlushRenderingCommands();
		Pixels.Reset();
		if (!Resource->ReadPixels(Pixels) || Pixels.Num() == 0)
		{
			continue;
		}
		for (FColor& Pixel : Pixels)
		{
			Pixel.A = 255;
		}
		Png.Reset();
		FImageUtils::PNGCompressImageArray(static_cast<int32>(Size.X), static_cast<int32>(Size.Y), TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
		FFileHelper::SaveArrayToFile(Png, *FString::Printf(TEXT("%s/Frame_%06d.png"), *Folder, FrameIndex++));
		++Written;
	}
	SKochLoadingScreen::CaptureClock = -1.0;
	UE_LOG(LogKochSimulator, Display, TEXT("Frame capture: loading screen, %d frames."), Written);
}