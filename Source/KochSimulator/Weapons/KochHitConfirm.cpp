// See KochHitConfirm.h.

#include "Weapons/KochHitConfirm.h"
#include "Combat/KochCombatTypes.h"
#include "GameFramework/PlayerController.h"
#include "ShooterCharacter.h"

void KochHitConfirm::Report(const FKochDamageInfo& Info)
{
	const APlayerController* Player = Cast<APlayerController>(Info.Instigator.Get());
	if (AShooterCharacter* Shooter = Player ? Cast<AShooterCharacter>(Player->GetPawn()) : nullptr; Shooter && Info.Damage > 0.0f)
	{
		Shooter->NotifyDamageDealt(Info);
	}
}
