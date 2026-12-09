// See KochWeaponData.h.

#include "Weapons/KochWeaponData.h"
#include "GameFramework/Controller.h"
#include "ShooterCharacter.h"
#include "ShooterWeapon.h"
#include "Weapons/KochInventoryComponent.h"

UKochWeaponData::UKochWeaponData()
{
	FireModes = { EKochFireMode::Auto, EKochFireMode::Semi };
}

float UKochWeaponData::GetZoneScale(EKochHitZone Zone) const
{
	const float* Scale = ZoneDamageScale.Find(Zone);
	return Scale ? *Scale : 1.0f;
}

float UKochWeaponData::GetZoneDamageScale(const AController* Instigator, EKochHitZone Zone)
{
	// the bullet may still be in flight after a weapon switch (tens of ms); the held weapon is close enough
	const AShooterCharacter* Shooter = Instigator ? Cast<AShooterCharacter>(Instigator->GetPawn()) : nullptr;
	const UKochInventoryComponent* Inventory = Shooter ? Shooter->GetInventory() : nullptr;
	const AShooterWeapon* Weapon = Inventory ? Inventory->GetHeldWeapon() : nullptr;
	const UKochWeaponData* Data = Weapon ? Weapon->GetWeaponData() : nullptr;
	return Data ? Data->GetZoneScale(Zone) : 1.0f;
}
