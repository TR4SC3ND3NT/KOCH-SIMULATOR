// Player controller of the main menu: applies saved settings, shows UKochMainMenuWidget with the mouse, and views
// through the level's first camera actor if it has one. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "KochMenuPlayerController.generated.h"

class UKochMainMenuWidget;

UCLASS()
class KOCHSIMULATOR_API AKochMenuPlayerController : public APlayerController
{
	GENERATED_BODY()

protected:
	virtual void BeginPlay() override;

	UPROPERTY()
	TObjectPtr<UKochMainMenuWidget> Menu;
};
