// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "KochSimulatorCharacter.h"
#include "ShooterWeaponHolder.h"
#include "ShooterCharacter.generated.h"

class AShooterWeapon;
class UAnimInstance;
class UInputAction;
class UInputComponent;
class UPawnNoiseEmitterComponent;
class UKochRecoilComponent;
class UKochStanceComponent;
class UKochViewMotionComponent;
class UKochInventoryComponent;
class UKochGuitarCaseComponent;
class USoundBase;
struct FKochRecoilSpec;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FBulletCountUpdatedDelegate, int32, MagazineSize, int32, Bullets);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDamagedDelegate, float, LifePercent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FReserveAmmoUpdatedDelegate, int32, Reserve, bool, bLimited);

/**
 *  A player controllable first person shooter character
 *  Weapons talk to it through the IShooterWeaponHolder interface; which gun or item is in hand is UKochInventoryComponent's job
 *  Manages health and death
 */
UCLASS(abstract)
class KOCHSIMULATOR_API AShooterCharacter : public AKochSimulatorCharacter, public IShooterWeaponHolder
{
	GENERATED_BODY()
	
	/** AI Noise emitter component */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	UPawnNoiseEmitterComponent* PawnNoiseEmitter;

	/** View recoil and fire shake */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UKochRecoilComponent> RecoilComponent;

	/** Aim down sights, sprint with stamina, crouch */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UKochStanceComponent> StanceComponent;

	/** Sight alignment, weapon sway, bob, landing dip, shot jolt */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UKochViewMotionComponent> ViewMotionComponent;

	/** Slots 1-4 (rifle, sidearm, melee, tool), draw / holster timing */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UKochInventoryComponent> InventoryComponent;

	/** Guitar case on the back; the rifle is packed in it */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UKochGuitarCaseComponent> GuitarCase;

protected:

	/** Fire weapon input action */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* FireAction;

	/** Switch weapon input action */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* SwitchWeaponAction;

	/** Holster key (Q): puts away what is in hand (the rifle back into the guitar case) or draws the last one */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* DrawWeaponAction;

	/** Reloads the current weapon (R) */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* ReloadAction;

	/** The rifle the hero carries from the start, packed in the guitar case (inventory Primary slot) */
	UPROPERTY(EditAnywhere, Category ="Weapons")
	TSubclassOf<AShooterWeapon> StarterWeaponClass;

	/** Spawns the next companion in front of the player (T) */
	UPROPERTY(EditAnywhere, Category ="Input")
	UInputAction* SpawnCompanionAction;

	/** Companions spawned by SpawnCompanionAction in turn: 1st press the first, 2nd the second, ... then again */
	UPROPERTY(EditAnywhere, Category ="Companion")
	TArray<TSubclassOf<APawn>> CompanionClasses;

	/** Index into CompanionClasses of the next spawn */
	int32 NextCompanion = 0;

	/** Older companions are removed past this count */
	UPROPERTY(EditAnywhere, Category ="Companion", meta = (ClampMin = 1, ClampMax = 20))
	int32 MaxCompanions = 8;

	/** Live companions, oldest first */
	TArray<TWeakObjectPtr<APawn>> Companions;

	/** Name of the first person mesh weapon socket */
	UPROPERTY(EditAnywhere, Category ="Weapons")
	FName FirstPersonWeaponSocket = FName("HandGrip_R");

	/** Name of the third person mesh weapon socket */
	UPROPERTY(EditAnywhere, Category ="Weapons")
	FName ThirdPersonWeaponSocket = FName("HandGrip_R");

	/** True first person: the camera sits in the body's head and the body holds the world gun (also on when the
	 *  arms-only first-person mesh has no mesh asset). Off: the template's arms rig with its own first-person gun. */
	UPROPERTY(EditAnywhere, Category ="Weapons")
	bool bTrueFirstPerson = false;

	/** Played (2D, quiet) when the player's round lands on someone; headshots have their own. */
	UPROPERTY(EditAnywhere, Category ="Weapons|Feedback")
	TObjectPtr<USoundBase> HitConfirmSound;

	UPROPERTY(EditAnywhere, Category ="Weapons|Feedback")
	TObjectPtr<USoundBase> HeadshotConfirmSound;

	/** Played when the player's hit kills. */
	UPROPERTY(EditAnywhere, Category ="Weapons|Feedback")
	TObjectPtr<USoundBase> KillConfirmSound;

	/** Camera punch on a kill (scale of UKochCameraPunchShake; 0: none); headshots and limbs off hit 1.5 times harder. */
	UPROPERTY(EditAnywhere, Category ="Weapons|Feedback", meta = (ClampMin = 0, ClampMax = 2))
	float KillPunchScale = 0.9f;

	/** A tap of the same punch on every round that lands (0: none): the player feels the hit, not only hears it. */
	UPROPERTY(EditAnywhere, Category ="Weapons|Feedback", meta = (ClampMin = 0, ClampMax = 1))
	float HitPunchScale = 0.15f;

	/** Hit confirms closer together than this are one (a shotgun's pellets give one tick). */
	double LastHitConfirmTime = -1.0;
	double LastHitPunchTime = -1.0;

	/** Max distance to use for aim traces */
	UPROPERTY(EditAnywhere, Category ="Aim", meta = (ClampMin = 0, ClampMax = 100000, Units = "cm"))
	float MaxAimDistance = 10000.0f;

	/** Max HP this character can have */
	UPROPERTY(EditAnywhere, Category="Health")
	float MaxHP = 500.0f;

	/** Current HP remaining to this character */
	float CurrentHP = 0.0f;

	/** Team ID for this character*/
	UPROPERTY(EditAnywhere, Category="Team")
	uint8 TeamByte = 0;

	/** Actor tag to grant this character when it dies */
	UPROPERTY(EditAnywhere, Category="Team")
	FName DeathTag = FName("Dead");

	/** Tag to pass to weapons and projectiles to identify their AI perception noise as player-generated */
	UPROPERTY(EditAnywhere, Category="Tags")
	FName PlayerTag = FName("Player");

	/** Mesh anim classes before any weapon was drawn, restored on holster */
	TSubclassOf<UAnimInstance> UnarmedFirstPersonAnimClass;
	TSubclassOf<UAnimInstance> UnarmedThirdPersonAnimClass;

	UPROPERTY(EditAnywhere, Category ="Destruction", meta = (ClampMin = 0, ClampMax = 10, Units = "s"))
	float RespawnTime = 5.0f;

	FTimerHandle RespawnTimer;

public:

	/** Bullet count updated delegate */
	FBulletCountUpdatedDelegate OnBulletCountUpdated;

	/** Damaged delegate */
	FDamagedDelegate OnDamaged;

	/** Spare rounds of the gun in hand changed (HUD "30 / 90"); bLimited false: not counted, show none. */
	UPROPERTY(BlueprintAssignable, Category="Weapons")
	FReserveAmmoUpdatedDelegate OnReserveAmmoUpdated;

public:

	/** Constructor */
	AShooterCharacter();

protected:

	/** Gameplay initialization */
	virtual void BeginPlay() override;

	/** Gameplay cleanup */
	virtual void EndPlay(EEndPlayReason::Type EndPlayReason) override;

	/** Set up input action bindings */
	virtual void SetupPlayerInputComponent(UInputComponent* InputComponent) override;

public:

	/** Handle incoming damage */
	virtual float TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

public:

	/** Handles aim inputs from either controls or UI interfaces */
	virtual void DoAim(float Yaw, float Pitch) override;

	/** Handles move inputs from either controls or UI interfaces */
	virtual void DoMove(float Right, float Forward)  override;

	/** Handles jump start inputs from either controls or UI interfaces */
	virtual void DoJumpStart()  override;

	/** Handles jump end inputs from either controls or UI interfaces */
	virtual void DoJumpEnd()  override;

	/** Handles start firing input */
	UFUNCTION(BlueprintCallable, Category="Input")
	void DoStartFiring();

	/** Handles stop firing input */
	UFUNCTION(BlueprintCallable, Category="Input")
	void DoStopFiring();

	/** Handles switch weapon input: next filled inventory slot */
	UFUNCTION(BlueprintCallable, Category="Input")
	void DoSwitchWeapon();

	/** Holsters what is in hand or draws the last held item */
	UFUNCTION(BlueprintCallable, Category="Input")
	void DoToggleWeapon();

	/** Reloads the current weapon */
	UFUNCTION(BlueprintCallable, Category="Input")
	void DoReload();

	/** Spawns the next companion of CompanionClasses 2.5 m in front, on the ground */
	UFUNCTION(BlueprintCallable, Category="Input")
	void DoSpawnCompanion();

public:

	//~Begin IShooterWeaponHolder interface

	/** Attaches a weapon's meshes to the owner */
	virtual void AttachWeaponMeshes(AShooterWeapon* Weapon) override;

	/** Plays the firing montage for the weapon */
	virtual void PlayFiringMontage(UAnimMontage* Montage) override;

	/** Applies weapon recoil to the owner */
	virtual void AddWeaponRecoil(float Recoil) override;

	/** Recoil of one simulated-bullet shot: view kick, shake, and the sprint breaks */
	virtual void AddWeaponKick(const FKochRecoilSpec& RecoilSpec) override;

	/** Bullet spread scale for the current stance */
	virtual float GetWeaponSpreadScale() const override;

	/** Updates the weapon's HUD with the current ammo count */
	virtual void UpdateWeaponHUD(int32 CurrentAmmo, int32 MagazineSize) override;

	/** Spare rounds of the gun in hand: forwarded to OnReserveAmmoUpdated */
	virtual void UpdateReserveAmmo(const AShooterWeapon* Weapon, int32 Reserve, bool bLimited) override;

	/** Reload progress: procedural dip / round-in jolt for guns that ask for it in their data */
	virtual void OnWeaponReloadStep(const AShooterWeapon* Weapon, EKochReloadStep Step) override;

	/** The body mesh in true first person (bTrueFirstPerson, or no arms-only mesh), else null */
	virtual USkeletalMeshComponent* GetFirstPersonBody() const override;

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

	/** Called when this character's HP is depleted */
	void Die();

	/** Called to allow Blueprint code to react to this character's death */
	UFUNCTION(BlueprintImplementableEvent, Category="Shooter", meta = (DisplayName = "On Death"))
	void BP_OnDeath();

	/** Called from the respawn timer to destroy this character and force the PC to respawn */
	void OnRespawn();

public:

	/** Returns true if the character is dead */
	bool IsDead() const;

	/** True if anything is in hand or being drawn / put away (LMB uses it instead of dropping a review mark) */
	bool HasWeaponDrawn() const;

	/** This player's hit landed (UKochHealthComponent reports every hit through KochHitConfirm::Report): tick / kill sound and punch. */
	void NotifyDamageDealt(const struct FKochDamageInfo& Info);

	/** Slots and what is in hand */
	UKochInventoryComponent* GetInventory() const { return InventoryComponent; }

	/** Sets the team ID for this character */
	void SetTeam(uint8 Team);
};
