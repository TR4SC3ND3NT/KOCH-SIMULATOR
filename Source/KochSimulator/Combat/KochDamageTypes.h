// Damage types that pick their own reactions: knife hits and takedowns. Used by AKochKnife; read by UKochHitReactionComponent.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/DamageType.h"
#include "KochDamageTypes.generated.h"

/** Knife stab or slash: no bullet exit mist, a heavier flinch. */
UCLASS()
class KOCHSIMULATOR_API UKochMeleeDamageType : public UDamageType
{
	GENERATED_BODY()
};

/** Silent kill from behind or on a blinded victim: the body slumps in a held death pose instead of being thrown. */
UCLASS()
class KOCHSIMULATOR_API UKochTakedownDamageType : public UKochMeleeDamageType
{
	GENERATED_BODY()
};
