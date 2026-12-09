// Hit / kill confirmation for the player: UKochHealthComponent reports every resolved hit here; if the player
// dealt it, the player character plays the confirm sound (and on a kill a small camera punch). One call per hit.

#pragma once

#include "CoreMinimal.h"

struct FKochDamageInfo;

namespace KochHitConfirm
{
	/** A hit was resolved (after zone scaling). Cheap no-op unless Info.Instigator is a player controller. */
	KOCHSIMULATOR_API void Report(const FKochDamageInfo& Info);
}
