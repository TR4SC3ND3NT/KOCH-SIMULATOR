// Game mode of L_MainMenu: no pawn, AKochMenuPlayerController shows the menu. Set on the map by
// Scripts/Unreal/story/setup_story_ui.py. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "KochMenuGameMode.generated.h"

UCLASS()
class KOCHSIMULATOR_API AKochMenuGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AKochMenuGameMode();

protected:
	/** The menu has no pawn: skip the spawn (and its "no class" error). */
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override {}
};
