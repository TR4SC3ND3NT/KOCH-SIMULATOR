// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "ShooterWeaponHolder.generated.h"

class AShooterWeapon;
class UAnimMontage;
struct FKochRecoilSpec;

/** Stages of a reload, for procedural handling motion. */
enum class EKochReloadStep : uint8
{
	Started,
	/** One round pushed into a tube magazine. */
	RoundIn,
	/** Finished or cancelled. */
	Ended
};


// This class does not need to be modified.
UINTERFACE(MinimalAPI)
class UShooterWeaponHolder : public UInterface
{
	GENERATED_BODY()
};

/**
 *  Common interface for Shooter Game weapon holder classes
 */
class KOCHSIMULATOR_API IShooterWeaponHolder
{
	GENERATED_BODY()

public:

	/** Attaches a weapon's meshes to the owner */
	virtual void AttachWeaponMeshes(AShooterWeapon* Weapon) = 0;

	/** Plays the firing montage for the weapon */
	virtual void PlayFiringMontage(UAnimMontage* Montage) = 0;

	/** Applies weapon recoil to the owner */
	virtual void AddWeaponRecoil(float Recoil) = 0;

	/** Recoil of one simulated-bullet shot (bUseBallistics weapons call this instead of AddWeaponRecoil). Default: none. */
	virtual void AddWeaponKick(const FKochRecoilSpec& Recoil) {}

	/** Scales bullet spread for the holder's stance (aiming, moving, crouched, airborne). */
	virtual float GetWeaponSpreadScale() const { return 1.0f; }

	/** Updates the weapon's HUD with the current ammo count */
	virtual void UpdateWeaponHUD(int32 CurrentAmmo, int32 MagazineSize) = 0;

	/** Spare rounds of the weapon changed (bLimited false: not counted). Default: none. */
	virtual void UpdateReserveAmmo(const AShooterWeapon* Weapon, int32 Reserve, bool bLimited) {}

	/** Reload progress, for handling motion. Default: none. */
	virtual void OnWeaponReloadStep(const AShooterWeapon* Weapon, EKochReloadStep Step) {}

	/** True first person: the body mesh the owner sees (camera in its head), which holds the gun's world mesh.
	 *  Null: the classic arms-only first-person rig with its own first-person gun mesh. */
	virtual class USkeletalMeshComponent* GetFirstPersonBody() const { return nullptr; }

	/** Calculates and returns the aim location for the weapon */
	virtual FVector GetWeaponTargetLocation() = 0;

	/** Gives a weapon of this class to the owner */
	virtual void AddWeaponClass(const TSubclassOf<AShooterWeapon>& WeaponClass) = 0;

	/** Activates the passed weapon */
	virtual void OnWeaponActivated(AShooterWeapon* Weapon) = 0;

	/** Deactivates the passed weapon */
	virtual void OnWeaponDeactivated(AShooterWeapon* Weapon) = 0;

	/** Notifies the owner that the weapon cooldown has expired and it's ready to shoot again */
	virtual void OnSemiWeaponRefire() = 0;
};
