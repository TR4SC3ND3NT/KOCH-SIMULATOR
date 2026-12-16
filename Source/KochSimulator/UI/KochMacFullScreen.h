// Full screen on Mac without the engine's blocking switch: FMacWindow waits in a loop for macOS to finish the full-screen
// animation, and when macOS refuses it (another app in front, a Space still closing) the game hangs at start for good.
// The game therefore always starts in a window and asks for full screen afterwards, like a click on the green button.
// No-op on other platforms. Used by UKochGameUserSettings. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"

namespace KochMacFullScreen
{
	/** Wants the game window in (or out of) full screen; retries a few times while the game is in front. */
	void Request(bool bFullScreen);
}
