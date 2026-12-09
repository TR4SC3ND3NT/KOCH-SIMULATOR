// Something the player can use with E: UKochInteractionSubsystem shows its prompt when it is in reach and calls
// Interact on the key. Implemented by documents (AKochDocumentPickup); C++ only. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "KochInteractable.generated.h"

class APlayerController;

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UKochInteractable : public UInterface
{
	GENERATED_BODY()
};

class KOCHSIMULATOR_API IKochInteractable
{
	GENERATED_BODY()

public:
	/** Text after the key cap ("Read memo"); empty = not usable right now. */
	virtual FText GetInteractPrompt() const = 0;

	virtual void Interact(APlayerController* Player) = 0;
};
