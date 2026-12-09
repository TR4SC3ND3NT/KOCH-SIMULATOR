// Anything the player holds besides the template guns: knife, pepper spray (and later throwables).
// The player inventory (R3 weapons) draws and holsters it; the item runs its own use logic. Implemented by C++ actors only.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "KochEquippable.generated.h"

class ACharacter;

/** Inventory slot; one item per slot, key = position + 1. Primary = the rifle from the guitar case. New values go at the end. */
UENUM(BlueprintType)
enum class EKochItemSlot : uint8
{
	Primary,
	Sidearm,
	Melee,
	Tool,
	Shotgun,
	SMG,
	/** Light machine gun. */
	Heavy,
	/** Frag and flashbang (thrown with G). */
	Throwable
};

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UKochEquippable : public UInterface
{
	GENERATED_BODY()
};

class KOCHSIMULATOR_API IKochEquippable
{
	GENERATED_BODY()

public:

	virtual EKochItemSlot GetItemSlot() const = 0;

	/** Drawn into Holder's hands; the item attaches itself to the first-person rig. */
	virtual void OnEquipped(ACharacter* Holder) = 0;

	/** Holstered or dropped; stop any use in progress. */
	virtual void OnUnequipped() = 0;

	/** Use button (LMB) pressed / released. */
	virtual void StartPrimaryUse() = 0;
	virtual void StopPrimaryUse() = 0;

	/** Draw time (s); the inventory blocks switching meanwhile. */
	virtual float GetEquipTime() const { return 0.4f; }
};
