// Copyright Epic Games, Inc. All Rights Reserved.
// KOCH: base of every enemy (AKochEnemyCharacter, AKochGuard, staff). Owns the shared damage wiring: zoned health,
// hit reactions, deaths that leave a corpse, and the blind/stagger status the AI reads.

#pragma once

#include "CoreMinimal.h"
#include "KochSimulatorCharacter.h"
#include "ShooterWeaponHolder.h"
#include "Combat/KochCombatTypes.h"
#include "ShooterNPC.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPawnDeathDelegate);

class AShooterWeapon;
class UKochHealthComponent;
class UKochHitReactionComponent;
class UKochStatusComponent;

/**
 *  A simple AI-controlled shooter game NPC
 *  Executes its behavior through a StateTree managed by its AI Controller
 *  Holds and manages a weapon
 */
UCLASS(abstract)
class KOCHSIMULATOR_API AShooterNPC : public AKochSimulatorCharacter, public IShooterWeaponHolder
{
	GENERATED_BODY()

	/** Zoned health (head / torso / arm / leg). Subobject names match the old AKochGuard so its Blueprint data carries over. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UKochHealthComponent> HealthComponent;

	/** Flinches, powered-ragdoll death, coughing when blinded. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UKochHitReactionComponent> HitReactionComponent;

	/** Blinded / staggered state, read by the AI. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UKochStatusComponent> StatusComponent;

public:

	AShooterNPC();

	/** Starting HP of template NPCs (KOCH enemies take theirs from difficulty tuning). Mirrors the health component during play. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
	float CurrentHP = 100.0f;

protected:

	/** Team byte for this character */
	UPROPERTY(EditAnywhere, Category="Team")
	uint8 TeamByte = 1;

	/** Actor tag to grant this character when it dies (the corpse also gets Koch::CorpseTag) */
	UPROPERTY(EditAnywhere, Category="Team")
	FName DeathTag = FName("Dead");

	/** A leg hit buckles the knee (crouch) for this long (s), slowing him to a limp. */
	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin=0, Units="s"))
	float KneeBuckleTime = 1.4f;

	/** Pointer to the equipped weapon */
	TObjectPtr<AShooterWeapon> Weapon;

	/** Type of weapon to spawn for this character */
	UPROPERTY(EditAnywhere, Category="Weapon")
	TSubclassOf<AShooterWeapon> WeaponClass;

	/** Name of the first person mesh weapon socket */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category ="Weapons")
	FName FirstPersonWeaponSocket = FName("HandGrip_R");

	/** Name of the third person mesh weapon socket */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category ="Weapons")
	FName ThirdPersonWeaponSocket = FName("HandGrip_R");

	/** Max range for aiming calculations */
	UPROPERTY(EditAnywhere, Category="Aim")
	float AimRange = 10000.0f;

	/** Cone variance to apply while aiming */
	UPROPERTY(EditAnywhere, Category="Aim")
	float AimVarianceHalfAngle = 10.0f;

	/** Minimum vertical offset from the target center to apply when aiming */
	UPROPERTY(EditAnywhere, Category="Aim")
	float MinAimOffsetZ = -35.0f;

	/** Maximum vertical offset from the target center to apply when aiming */
	UPROPERTY(EditAnywhere, Category="Aim")
	float MaxAimOffsetZ = -60.0f;

	/** Actor currently being targeted */
	TObjectPtr<AActor> CurrentAimTarget;

	/** If true, this character is currently shooting its weapon */
	bool bIsShooting = false;

	/** If true, this character has already died */
	bool bIsDead = false;

public:

	/** Delegate called when this NPC dies */
	FPawnDeathDelegate OnPawnDeath;

	UKochHealthComponent* GetHealthComponent() const { return HealthComponent; }
	UKochHitReactionComponent* GetHitReactionComponent() const { return HitReactionComponent; }
	UKochStatusComponent* GetStatusComponent() const { return StatusComponent; }

	bool IsDead() const { return bIsDead; }

	/** Pepper spray in the eyes: cannot aim or see. */
	bool IsBlinded() const;

	/** A knife takedown is about to land: stop shooting and moving, stand still for Duration seconds (s). */
	void PrepareForTakedown(float Duration);

protected:

	/** Gameplay initialization */
	virtual void BeginPlay() override;

	/** Gameplay cleanup */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:

	/** Zoned damage through the health component; reactions, kill feed and death. A dead body only wakes its ragdoll. */
	virtual float TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

public:

	//~Begin IShooterWeaponHolder interface

	/** Attaches a weapon's meshes to the owner */
	virtual void AttachWeaponMeshes(AShooterWeapon* Weapon) override;

	/** Plays the firing montage for the weapon */
	virtual void PlayFiringMontage(UAnimMontage* Montage) override;

	/** Applies weapon recoil to the owner */
	virtual void AddWeaponRecoil(float Recoil) override;

	/** Updates the weapon's HUD with the current ammo count */
	virtual void UpdateWeaponHUD(int32 CurrentAmmo, int32 MagazineSize) override;

	/** Calculates and returns the aim location for the weapon */
	virtual FVector GetWeaponTargetLocation() override;

	/** Gives a weapon of this class to the owner */
	virtual void AddWeaponClass(const TSubclassOf<AShooterWeapon>& WeaponClass) override;

	/** Activates the passed weapon */
	virtual void OnWeaponActivated(AShooterWeapon* Weapon) override;

	/** Deactivates the passed weapon */
	virtual void OnWeaponDeactivated(AShooterWeapon* Weapon) override;

	/** Notifies the owner that the weapon cooldown has expired and it's ready to shoot again */
	virtual void OnSemiWeaponRefire() override;

	//~End IShooterWeaponHolder interface

protected:

	/** Called when HP is depleted and the character should die */
	void Die();

	/** Last step of Die(): drops the weapon and starts the death reaction (powered ragdoll, or limp at once for a headshot). */
	virtual void StartDeathPhysics();

	/** Max health from difficulty tuning; bKeepFraction keeps the current health share (mid-fight difficulty change). */
	void SetMaxHealth(float NewMaxHealth, bool bKeepFraction);

	/** Hit that killed this NPC; drives the death reaction. */
	FKochDamageInfo KillingHit;

private:

	/** Flinch, stagger and (legs) knee buckle for a hit that did not kill. */
	void ReactToHit(const FKochDamageInfo& Info);

	/** Blind or stagger started or ended. */
	UFUNCTION()
	void HandleStatusChanged(UKochStatusComponent* Status);

	void StopAIMovement() const;
	void EndKneeBuckle();

	FTimerHandle KneeBuckleTimer;

	bool bKneeBuckled = false;
	bool bWasBlinded = false;

	/** SetMaxHealth ran (tuning may precede BeginPlay); BeginPlay then keeps it instead of CurrentHP. */
	bool bMaxHealthSet = false;

public:

	/** Signals this character to start shooting at the passed actor. Refused while dead, blinded or staggered. */
	void StartShooting(AActor* ActorToShoot);

	/** Signals this character to stop shooting */
	void StopShooting();
};
