// See KochMenuGameMode.h.

#include "UI/KochMenuGameMode.h"
#include "UI/KochMenuPlayerController.h"

AKochMenuGameMode::AKochMenuGameMode()
{
	PlayerControllerClass = AKochMenuPlayerController::StaticClass();
	DefaultPawnClass = nullptr;
}
