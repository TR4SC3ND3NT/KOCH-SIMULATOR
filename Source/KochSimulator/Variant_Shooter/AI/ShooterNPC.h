// Copyright Epic Games, Inc. All Rights Reserved.
// KOCH: base of every enemy (AKochEnemyCharacter, AKochGuard, staff). Owns the shared damage wiring: zoned health,
// hit reactions, deaths that leave a corpse (or a slow death on the floor), knee-shot surrender, arm-shot disarm, pain voices,
// and the status the AI reads (blinded, staggered, disarmed, downed, surrendered).

#pragma once

#include "CoreMinimal.h"
#include "KochSimulatorCharacter.h"
#include "ShooterWeaponHolder.h"
#include "Combat/KochCombatTypes.h"
#include "ShooterNPC.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPawnDeathDelegate);

class AShooterWeapon;
class UKochDyingComponent;
class UKochGoreComponent;
class UKochHealthComponent;
class UKochHitReactionComponent;
class UKochStatusComponent;
class UKochVoiceSet;
enum class EKochVoiceCue : uint8;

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

	/** Blinded / staggered / disarmed / downed / surrendered state, read by the AI. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UKochStatusComponent> StatusComponent;

	/** Slow deaths (clutching, crawling, bleeding out) and surrender pleas. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UKochDyingComponent> DyingComponent;

	/** Damage per body part; limbs and the head come off, the belly opens (dismemberment). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UKochGoreComponent> GoreComponent;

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

	/** Seconds a leg, arm or blade hit leaves him open to a finisher (the player's melee key; "[V] Finish"). */
	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin=0, Units="s"))
	float FinishableTime = 1.6f;

	/** Share of non-lethal arm hits that knock the gun out of his hands (upper arm / forearm and hand). */
	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin=0, ClampMax=1))
	float WeaponDropChanceArm = 0.25f;

	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin=0, ClampMax=1))
	float WeaponDropChanceHand = 0.6f;

	/** A dropped gun this close (cm) is picked up again by himself; farther away the AI decides (TryPickUpWeapon). */
	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin=0, Units="cm"))
	float WeaponPickupReach = 200.0f;

	/** Pain and death voice. Default: /Game/KochSimulator/Combat/DA_KochVoice_Default (Scripts/Unreal/Combat/setup_kills.py). */
	UPROPERTY(EditAnywhere, Category="Damage")
	TSoftObjectPtr<UKochVoiceSet> VoiceSetAsset;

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

	bool bBossBody = false;

public:

	/** Delegate called when this NPC dies */
	FPawnDeathDelegate OnPawnDeath;

	UKochHealthComponent* GetHealthComponent() const { return HealthComponent; }
	UKochHitReactionComponent* GetHitReactionComponent() const { return HitReactionComponent; }
	UKochStatusComponent* GetStatusComponent() const { return StatusComponent; }
	UKochDyingComponent* GetDyingComponent() const { return DyingComponent; }
	UKochGoreComponent* GetGoreComponent() const { return GoreComponent; }

	/** The gun he carries (in hand, or lying where he dropped it); null when he has none. */
	AShooterWeapon* GetWeapon() const { return Weapon; }

	/** Out of the fight: dead, or dying on the floor (then IsDying is also true). */
	bool IsDead() const { return bIsDead; }

	/** Bleeding out on the floor; one more hit finishes him. */
	bool IsDying() const;

	/** Kneeling with hands up after a knee shot. */
	bool IsSurrendered() const;

	/** Gun lying on the floor while disarmed (null otherwise). */
	AActor* GetDroppedWeapon() const;

	/** Disarmed and the gun within WeaponPickupReach: bends down and takes it (about 0.7 s). False when it is out of reach. */
	bool TryPickUpWeapon();

	/** Voices Cue from his voice set (pain, death, call for help...), within the world's voice cap. */
	void Speak(EKochVoiceCue Cue) const;

	/** A boss: no one-shot kills through the head or a lost limb, no surrender, no stagger from every bullet; a knife takedown
	 *  costs him a share of his health instead of his life. */
	void SetBossBody();
	bool IsBossBody() const { return bBossBody; }

	/** After BeginPlay: overrides the random pitch of his voice set (zombies groan low). */
	void SetVoicePitch(float Pitch);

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

	/** HP is gone: out of the fight. bSlowly: he goes down and bleeds out (UKochDyingComponent) instead of dying at once. */
	void Die(bool bSlowly = false);

	/** Last step of Die(): drops the weapon and starts the death reaction (powered ragdoll, or limp at once for a headshot). */
	virtual void StartDeathPhysics();

	/** Max health from difficulty tuning; bKeepFraction keeps the current health share (mid-fight difficulty change). */
	void SetMaxHealth(float NewMaxHealth, bool bKeepFraction);

	/** Hit that killed this NPC; drives the death reaction. */
	FKochDamageInfo KillingHit;

	/**
	 * The gun mesh leaves the hand and falls under physics with Velocity (cm/s). It passes through bodies at first (it starts
	 * inside the hand: a collision there threw gun and body apart) and touches them again after GunClearTime.
	 */
	void ReleaseGunMesh(USkeletalMeshComponent& Gun, const FVector& Velocity);

private:

	/** Flinch, stagger and (legs) knee buckle for a hit that did not kill. */
	void ReactToHit(const FKochDamageInfo& Info);

	/** Blind or stagger started or ended. */
	UFUNCTION()
	void HandleStatusChanged(UKochStatusComponent* Status);

	void StopAIMovement() const;
	void StopAILogic() const;
	void EndKneeBuckle();

	/** Knocks the gun out of the hands; bAutoPickUp: he tries to take it back when it lands at his feet. */
	void DropWeapon(const FVector& Push, bool bAutoPickUp, float Speed = 220.0f);
	void RetryPickUp();
	void FinishPickUp();

	/** Knee shot: kneels, drops the gun, begs. */
	void StartSurrender();

	/** A hit on a man already down: it finishes him. */
	void FinishOff(const FKochDamageInfo& Info);

	void HandleBledOut();

	/** The voice line for a death that is instant (silence for most headshots, gurgling for the throat). */
	void SpeakDeath(const FKochDamageInfo& Info) const;

	FTimerHandle KneeBuckleTimer;
	FTimerHandle PickupTimer;
	FTimerHandle GunClearTimer;

	/** ReleaseGunMesh: the dropped gun collides with bodies again. */
	void LetGunTouchBodies();

	UPROPERTY(Transient)
	TObjectPtr<UKochVoiceSet> VoiceSet;

	/** His own pitch inside the voice set's range. */
	float VoicePitch = 1.0f;

	/** Collision profile of the gun mesh before it was dropped, restored on pick-up. */
	FName GunCollisionProfile;
	int32 PickupTries = 0;
	bool bPickingUp = false;
	bool bSurrendered = false;

	/** The gun is out of his hands (dropped, knocked away, or fallen with him). */
	bool bGunDropped = false;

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
