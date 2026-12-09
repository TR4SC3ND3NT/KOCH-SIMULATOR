// KOCH security guard on the template's mesh and StateTree. All damage logic (zones, reactions, corpse) now lives in AShooterNPC;
// this class stays only so Content/KochSimulator/AI/BP_KochGuard keeps its parent. New enemies derive from AKochEnemyCharacter.

#pragma once

#include "CoreMinimal.h"
#include "Variant_Shooter/AI/ShooterNPC.h"
#include "KochGuard.generated.h"

UCLASS(abstract)
class KOCHSIMULATOR_API AKochGuard : public AShooterNPC
{
	GENERATED_BODY()
};
