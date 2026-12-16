// See KochMacFullScreen.h.

#include "UI/KochMacFullScreen.h"

#if PLATFORM_MAC
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "GenericPlatform/GenericWindow.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Widgets/SWindow.h"
#include "KochSimulator.h"
#include "Mac/MacSystemIncludes.h"

namespace
{
	constexpr float MacFullScreenCheck = 0.5f;     // s
	constexpr double MacFullScreenRetry = 4.0;     // s: the animation takes about one
	constexpr int32 MacFullScreenAttempts = 6;

	bool bMacWanted = false;
	int32 MacAttemptsLeft = 0;
	double MacNextTry = 0.0;
	FTSTicker::FDelegateHandle MacTicker;

	NSWindow* GameWindow()
	{
		const TSharedPtr<SWindow> Window = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr;
		const TSharedPtr<FGenericWindow> Native = Window ? Window->GetNativeWindow() : nullptr;
		return Native ? static_cast<NSWindow*>(Native->GetOSWindowHandle()) : nullptr;
	}

	bool TickFullScreen(float)
	{
		NSWindow* Window = GameWindow();
		if (!Window)
		{
			return true; // not there yet
		}
		const bool bIs = ([Window styleMask] & NSWindowStyleMaskFullScreen) != 0;
		if (bIs == bMacWanted || MacAttemptsLeft <= 0)
		{
			if (bIs != bMacWanted)
			{
				UE_LOG(LogKochSimulator, Warning, TEXT("Full screen: macOS did not switch; staying in the window."));
			}
			MacTicker.Reset();
			return false;
		}
		if (FPlatformTime::Seconds() < MacNextTry || !FPlatformApplicationMisc::IsThisApplicationForeground())
		{
			return true;
		}
		MacNextTry = FPlatformTime::Seconds() + MacFullScreenRetry;
		--MacAttemptsLeft;
		dispatch_async(dispatch_get_main_queue(), ^{
			[Window toggleFullScreen:nil];
		});
		return true;
	}
}
#endif

void KochMacFullScreen::Request(bool bFullScreen)
{
#if PLATFORM_MAC
	if (GIsEditor || FApp::IsUnattended() || FParse::Param(FCommandLine::Get(), TEXT("windowed")))
	{
		return;
	}
	bMacWanted = bFullScreen;
	MacAttemptsLeft = MacFullScreenAttempts;
	MacNextTry = FPlatformTime::Seconds() + 1.0; // the window settles first
	if (!MacTicker.IsValid())
	{
		MacTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&TickFullScreen), MacFullScreenCheck);
	}
#endif
}
