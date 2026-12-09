// Enhanced Input modifier that applies the player's look sensitivity and invert-Y (UKochGameUserSettings) to a mapping.
// AShooterPlayerController appends it at run time to every mouse / right-stick mapping of transient copies of its
// mapping contexts, so no input asset is edited. Approach after Lyra's settings-driven aim modifiers. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "InputModifiers.h"
#include "KochLookInputModifier.generated.h"

class UInputMappingContext;

UCLASS(NotBlueprintable, meta = (DisplayName = "KOCH Look Settings"))
class KOCHSIMULATOR_API UKochLookInputModifier : public UInputModifier
{
	GENERATED_BODY()

public:
	/** True for the keys that drive the view: mouse axes and the right stick. */
	static bool IsLookKey(const FKey& Key);

	/** Copy of Source (outer: Owner) with this modifier last on every look-key mapping; Source when it has none. */
	static UInputMappingContext* MakeTunedCopy(const UInputMappingContext* Source, UObject* Owner);

protected:
	virtual FInputActionValue ModifyRaw_Implementation(const UEnhancedPlayerInput* PlayerInput, FInputActionValue CurrentValue, float DeltaTime) override;
};
