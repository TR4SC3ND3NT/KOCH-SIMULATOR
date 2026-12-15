// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ShooterWeaponHolder.h"
#include "Animation/AnimInstance.h"
#include "Combat/KochCombatTypes.h"
#include "Weapons/KochWeaponData.h"
#include "ShooterWeapon.generated.h"

class IShooterWeaponHolder;
class AShooterProjectile;
class USkeletalMeshComponent;
class UAnimMontage;
class UAnimInstance;
class UStaticMesh;
class USoundBase;
class UTexture2D;
class UPointLightComponent;

/**
 *  Base class for a simple first person shooter weapon
 *  Provides both first person and third person perspective meshes
 *  Handles ammo and firing logic
 *  Interacts with the weapon owner through the ShooterWeaponHolder interface
 */
UCLASS(abstract)
class KOCHSIMULATOR_API AShooterWeapon : public AActor
{
	GENERATED_BODY()
	
	/** First person perspective mesh */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	USkeletalMeshComponent* FirstPersonMesh;

	/** Third person perspective mesh */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	USkeletalMeshComponent* ThirdPersonMesh;

	/** One-frame-or-two light at the muzzle per shot; lights the room the way a real flash does */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	UPointLightComponent* MuzzleLight;

	/** Flash sprite and post-burst smoke at the muzzle */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UKochMuzzleFxComponent> MuzzleFx;

protected:

	/** Optional static model drawn instead of the first-person skeletal mesh (which keeps providing the sockets). */
	UPROPERTY(EditAnywhere, Category="Mesh")
	TObjectPtr<UStaticMesh> FirstPersonModel;

	/** Places FirstPersonModel relative to the first-person skeletal mesh. */
	UPROPERTY(EditAnywhere, Category="Mesh")
	FTransform FirstPersonModelTransform;

	/** The real muzzle relative to MuzzleSocketName (socket space, cm): a model on a template skeleton rarely ends exactly there. */
	UPROPERTY(EditAnywhere, Category="Aim")
	FVector MuzzleSocketOffset = FVector::ZeroVector;

	/** Flight speed of spawned projectiles (cm/s; 0 keeps the projectile's own). Enemy pistols ~25000: a round, not a foam dart. */
	UPROPERTY(EditAnywhere, Category="Ammo", meta=(ClampMin=0, Units="cm/s"))
	float ProjectileSpeed = 25000.0f;

	/**
	 * Every n-th round draws a tracer (0: never): enemy guns (no weapon data) use this, so the player sees where fire comes
	 * from; the player's guns use their data's TracerEvery, at most PlayerTracerEvery.
	 */
	UPROPERTY(EditAnywhere, Category="Effects", meta=(ClampMin=0))
	int32 TracerEveryWithoutData = 1;

	/** The player's own rounds: at least every n-th one draws a tracer, so he sees where his fire goes. */
	static constexpr int32 PlayerTracerEvery = 2;

	/** Rounds since the trigger went down (smoke after a burst) and since spawn (tracer cadence). */
	int32 ShotsInBurst = 0;
	int32 ShotCounter = 0;

	/** The holder is a true-first-person body: its world gun mesh is the one everybody, the owner included, sees. */
	bool bBodyView = false;

	UPROPERTY(Transient)
	TObjectPtr<class UStaticMeshComponent> FirstPersonModelComponent;

	UPROPERTY(Transient)
	TObjectPtr<class UStaticMeshComponent> ThirdPersonModelComponent;

protected:

	/** Cast pointer to the weapon owner */
	IShooterWeaponHolder* WeaponOwner;

	/** Data-driven weapon (player guns): overrides the ammo, fire, recoil, sound, anim and UI values below at BeginPlay.
	 *  Empty: the Blueprint values are used as they are (enemy hitscan guns). */
	UPROPERTY(EditAnywhere, Category="Weapon Data")
	TObjectPtr<UKochWeaponData> WeaponData;

	/** Trigger mode now; index into WeaponData->FireModes. */
	EKochFireMode FireMode = EKochFireMode::Semi;
	int32 FireModeIndex = 0;

	/** Rounds per trigger pull in Burst mode, and how many of the current burst are still to come. */
	int32 BurstCount = 3;
	int32 BurstShotsLeft = 0;

	/** A press arrived before the cyclic rate allowed another round; it fires as soon as the bolt is back. */
	bool bShotQueued = false;

	/** RefireTimer is the looping full-auto / burst timer (not the one-shot cooldown). */
	bool bRefireLooping = false;

	/** Type of projectiles this weapon will shoot */
	UPROPERTY(EditAnywhere, Category="Ammo")
	TSubclassOf<AShooterProjectile> ProjectileClass;

	/** Fire simulated bullets (UKochBallisticsSubsystem: real speed, drop, hit zones, penetration) instead of spawning ProjectileClass */
	UPROPERTY(EditAnywhere, Category="Ammo")
	bool bUseBallistics = false;

	/** The round this weapon fires when bUseBallistics is set */
	UPROPERTY(EditAnywhere, Category="Ammo", meta = (EditCondition = "bUseBallistics"))
	FKochBulletSpec BulletSpec;

	/** Recoil and spread when bUseBallistics is set. AimVariance is then the resting spread from the hip (cone half-angle, degrees). */
	UPROPERTY(EditAnywhere, Category="Ammo", meta = (EditCondition = "bUseBallistics"))
	FKochRecoilSpec Recoil;

	/** Spread added by recent shots (degrees); cools down between shots */
	float SpreadHeat = 0.0f;

	/** Seconds the muzzle light stays on per shot (0: no flash) */
	UPROPERTY(EditAnywhere, Category="Muzzle Flash", meta = (ClampMin = 0, ClampMax = 0.5, Units = "s"))
	float MuzzleFlashTime = 0.05f;

	/** Timer that switches the muzzle light off */
	FTimerHandle MuzzleFlashTimer;

	/** Number of bullets in a magazine */
	UPROPERTY(EditAnywhere, Category="Ammo", meta = (ClampMin = 0, ClampMax = 100))
	int32 MagazineSize = 10;

	/** Number of bullets in the current magazine */
	int32 CurrentBullets = 0;

	/** Montage played on the owner while reloading (optional) */
	UPROPERTY(EditAnywhere, Category="Ammo")
	UAnimMontage* ReloadMontage;

	/** Time to swap the magazine; firing is blocked until it ends */
	UPROPERTY(EditAnywhere, Category="Ammo", meta = (ClampMin = 0, ClampMax = 10, Units = "s"))
	float ReloadTime = 2.0f;

	/** True while a reload is in progress */
	bool bReloading = false;

	/** Timer that completes the reload */
	FTimerHandle ReloadTimer;

	/** Spent case ejected per shot (none: no ejection). Simulated physics, destroyed after ShellLifeSpan. */
	UPROPERTY(EditAnywhere, Category="Shells")
	UStaticMesh* ShellMesh;

	/** Scale of ShellMesh (the engine cylinder is 100 cm; a 7.62x39 case is ~1.1 x 3.9 cm) */
	UPROPERTY(EditAnywhere, Category="Shells")
	FVector ShellScale = FVector(0.011f, 0.011f, 0.039f);

	/** Ejection point relative to the muzzle, in view space: X forward, Y right, Z up (cm) */
	UPROPERTY(EditAnywhere, Category="Shells")
	FVector ShellEjectOffset = FVector(-35.0f, 4.0f, 2.0f);

	/** Ejection speed to the right / up (cm/s); each shot varies it by +-20 % */
	UPROPERTY(EditAnywhere, Category="Shells")
	FVector2D ShellEjectSpeed = FVector2D(320.0f, 160.0f);

	/** Seconds a spent case stays in the world */
	UPROPERTY(EditAnywhere, Category="Shells", meta = (ClampMin = 0.5, ClampMax = 30, Units = "s"))
	float ShellLifeSpan = 5.0f;
	
	/** Shot sound at the muzzle for every shot (none: silent); distance falloff comes from the asset attenuation. */
	UPROPERTY(EditAnywhere, Category="Sound")
	TObjectPtr<USoundBase> FireSound;

	/** Optional static model drawn instead of the third-person skeletal mesh (which keeps providing the sockets). */
	UPROPERTY(EditAnywhere, Category="Mesh")
	TObjectPtr<UStaticMesh> ThirdPersonModel;

	/** Places ThirdPersonModel relative to the third-person skeletal mesh. */
	UPROPERTY(EditAnywhere, Category="Mesh")
	FTransform ThirdPersonModelTransform;

	/** Instant hit (CS style): a trace from the shooter's eyes instead of a flying projectile. Damage comes from ProjectileClass defaults. */
	UPROPERTY(EditAnywhere, Category="Hitscan")
	bool bHitscan = false;

	/** Max hit distance of a hitscan shot. */
	UPROPERTY(EditAnywhere, Category="Hitscan", meta = (ClampMin = 100, Units = "cm", EditCondition = "bHitscan"))
	float HitscanRange = 20000.0f;

	/** A hitscan shot passing this close to the victim's head bone is a headshot (scaled by the victim). */
	UPROPERTY(EditAnywhere, Category="Hitscan", meta = (ClampMin = 1, ClampMax = 50, Units = "cm", EditCondition = "bHitscan"))
	float HeadshotRadius = 14.0f;

	/** Damage multiplier of a hitscan headshot (CS2 AK-47: 4). */
	UPROPERTY(EditAnywhere, Category="Hitscan", meta = (ClampMin = 1, ClampMax = 10, EditCondition = "bHitscan"))
	float HeadshotDamageMultiplier = 1.0f;

	/** Played at the weapon when a reload starts (optional; use with a reload montage that has no sounds). */
	UPROPERTY(EditAnywhere, Category="Sound")
	TObjectPtr<USoundBase> ReloadSound;

	/** Projectiles per trigger pull (shotgun pellets); each one deals the projectile's full HitDamage. */
	UPROPERTY(EditAnywhere, Category="Aim", meta = (ClampMin = 1, ClampMax = 16))
	int32 ProjectilesPerShot = 1;

	/** Cone half-angle the pellets spread in (only with ProjectilesPerShot > 1). */
	UPROPERTY(EditAnywhere, Category="Aim", meta = (ClampMin = 0, ClampMax = 30, Units = "Degrees"))
	float PelletSpread = 4.0f;

	/** White silhouette shown in the kill feed between killer and victim (CS style, our own art). */
	UPROPERTY(EditAnywhere, Category="UI")
	TObjectPtr<UTexture2D> KillFeedIcon;

	/** Animation montage to play when firing this weapon */
	UPROPERTY(EditAnywhere, Category="Animation")
	UAnimMontage* FiringMontage;

	/** AnimInstance class to set for the first person character mesh when this weapon is active */
	UPROPERTY(EditAnywhere, Category="Animation")
	TSubclassOf<UAnimInstance> FirstPersonAnimInstanceClass;

	/** AnimInstance class to set for the third person character mesh when this weapon is active */
	UPROPERTY(EditAnywhere, Category="Animation")
	TSubclassOf<UAnimInstance> ThirdPersonAnimInstanceClass;

	/** Cone half-angle for variance while aiming */
	UPROPERTY(EditAnywhere, Category="Aim", meta = (ClampMin = 0, ClampMax = 90, Units = "Degrees"))
	float AimVariance = 0.0f;

	/** Amount of firing recoil to apply to the owner */
	UPROPERTY(EditAnywhere, Category="Aim", meta = (ClampMin = 0, ClampMax = 100))
	float FiringRecoil = 0.0f;

	/** Name of the first person muzzle socket where projectiles will spawn */
	UPROPERTY(EditAnywhere, Category="Aim")
	FName MuzzleSocketName;

	/** Point the eye lines up with when aiming, in muzzle-socket space: X along the barrel, Z up (cm). Template rifle: the optic window. */
	UPROPERTY(EditAnywhere, Category="Aim")
	FVector SightOffset = FVector(-38.0, 0.0, 6.3);

	/** Distance ahead of the muzzle that bullets will spawn at */
	UPROPERTY(EditAnywhere, Category="Aim", meta = (ClampMin = 0, ClampMax = 1000, Units = "cm"))
	float MuzzleOffset = 10.0f;

	/** If true, this weapon will automatically fire at the refire rate */
	UPROPERTY(EditAnywhere, Category="Refire")
	bool bFullAuto = false;

	/** Time between shots for this weapon. Affects both full auto and semi auto modes */
	UPROPERTY(EditAnywhere, Category="Refire", meta = (ClampMin = 0, ClampMax = 5, Units = "s"))
	float RefireRate = 0.5f;

	/** Game time of last shot fired, used to enforce refire rate on semi auto */
	float TimeOfLastShot = 0.0f;

	/** If true, the weapon is currently firing */
	bool bIsFiring = false;

	/** Timer to handle full auto refiring */
	FTimerHandle RefireTimer;

	/** Cast pawn pointer to the owner for AI perception system interactions */
	TObjectPtr<APawn> PawnOwner;

	/** Loudness of the shot for AI perception system interactions */
	UPROPERTY(EditAnywhere, Category="Perception", meta = (ClampMin = 0, ClampMax = 100))
	float ShotLoudness = 1.0f;

	/** Max range of shot AI perception noise */
	UPROPERTY(EditAnywhere, Category="Perception", meta = (ClampMin = 0, ClampMax = 100000, Units = "cm"))
	float ShotNoiseRange = 5000.0f; // cm; enemies hear gunfire across a courtyard (was 300)

	/** Tag to apply to noise generated by shooting this weapon */
	UPROPERTY(EditAnywhere, Category="Perception")
	FName NoiseOwnerTag = FName("Shot");

public:	

	/** Constructor */
	AShooterWeapon();

protected:
	
	/** Gameplay initialization */
	virtual void BeginPlay() override;

	/** Gameplay Cleanup */
	virtual void EndPlay(EEndPlayReason::Type EndPlayReason) override;

protected:

	/** Called when the weapon's owner is destroyed */
	UFUNCTION()
	void OnOwnerDestroyed(AActor* DestroyedActor);

public:

	/** Activates this weapon and gets it ready to fire */
	void ActivateWeapon(const FName& OwnerTag);

	/** Deactivates this weapon */
	void DeactivateWeapon();

	/** Start firing this weapon */
	void StartFiring();

	/** Stop firing this weapon */
	void StopFiring();

	/** Starts a reload unless one is running or the magazine is full */
	void StartReload();

	/** True while reloading */
	bool IsReloading() const { return bReloading; }

	/** 0..1 through a magazine reload (first-person hand choreography); negative when not reloading or loading by the round. */
	float GetReloadProgress() const;

	/** True while the trigger is held or a burst / queued shot is still to come */
	bool IsFiring() const { return bIsFiring || bShotQueued || BurstShotsLeft > 0; }

	/** Next mode in WeaponData->FireModes (selector click). False if the weapon has only one mode. */
	bool CycleFireMode();

	EKochFireMode GetFireMode() const { return FireMode; }

	/** Null for Blueprint-only weapons. */
	const UKochWeaponData* GetWeaponData() const { return WeaponData; }

	/** Seconds to raise / put away (data, or short defaults for Blueprint-only weapons). */
	float GetDrawTime() const { return WeaponData ? WeaponData->DrawTime : 0.4f; }
	float GetHolsterTime() const { return WeaponData ? WeaponData->HolsterTime : 0.3f; }

	/** Plays a handling sound of the data (draw, holster, ...) at the weapon; nothing if unset. */
	void PlayHandlingSound(USoundBase* Sound) const;

protected:

	/** Copies WeaponData over the Blueprint values (BeginPlay, before the first magazine is filled) */
	void ApplyWeaponData();

	/** Fire the weapon */
	virtual void Fire();

	/** Fires a press that came in before the cyclic rate allowed it */
	void FireQueuedShot();

	/** Called when the refire rate time has passed while shooting semi auto weapons */
	void FireCooldownExpired();

	/** Fire a projectile towards the target location */
	virtual void FireProjectile(const FVector& TargetLocation);

	/** One instant shot along Direction from the shooter's eyes; applies point damage to a hit character. */
	void FireHitscan(const FVector& Start, const FVector& Direction);
	/** Fire one simulated round towards the target location (bUseBallistics); ProjectilesPerShot pellets in a PelletSpread cone */
	FVector FireBullet(const FVector& TargetLocation);

	/** Switches the muzzle light off again */
	void EndMuzzleFlash();

	/** Refills the magazine at the end of a reload */
	void FinishReload();

	/** Ejects one spent case from the side of the weapon */
	void EjectShell();

	/** Calculates the spawn transform for projectiles shot by this weapon */
	FTransform CalculateProjectileSpawnTransform(const FVector& TargetLocation) const;

public:

	/** World location of the sight point on the first person mesh (see SightOffset) */
	FVector GetSightLocation() const;

	/** The muzzle the rounds leave from: socket of the gameplay gun mesh plus MuzzleSocketOffset. */
	FTransform GetMuzzleTransform() const;

	/** Where the left hand holds the gun (world): a "LeftHandIK" socket on the visible mesh, else WeaponData->Grip.LeftHand. */
	UFUNCTION(BlueprintPure, Category="Weapon")
	FTransform GetLeftHandIKTransform() const;

	/** The mesh everything is measured on: the world mesh in true first person / for AI, else the first-person one. */
	USkeletalMeshComponent* GetGameplayMesh() const;

	/** Testing aid (koch.WeaponTune): live sight / muzzle offsets while aiming, to copy the values into the setup script. */
	void SetTuning(const FVector* InSightOffset, const FVector* InMuzzleOffset);
	FVector GetSightOffset() const { return SightOffset; }
	FVector GetMuzzleSocketOffset() const { return MuzzleSocketOffset; }

	/** Returns the first person mesh */
	UFUNCTION(BlueprintPure, Category="Weapon")
	USkeletalMeshComponent* GetFirstPersonMesh() const { return FirstPersonMesh; };

	/** Returns the third person mesh */
	UFUNCTION(BlueprintPure, Category="Weapon")
	USkeletalMeshComponent* GetThirdPersonMesh() const { return ThirdPersonMesh; };

	UTexture2D* GetKillFeedIcon() const { return KillFeedIcon; }

	/** Returns the first person anim instance class */
	const TSubclassOf<UAnimInstance>& GetFirstPersonAnimInstanceClass() const;

	/** Returns the third person anim instance class */
	const TSubclassOf<UAnimInstance>& GetThirdPersonAnimInstanceClass() const;

	/** Returns the magazine size */
	int32 GetMagazineSize() const { return MagazineSize; };

	/** Returns the current bullet count */
	int32 GetBulletCount() const { return CurrentBullets; }

	/** Spare rounds (meaningful only with HasLimitedReserve). */
	int32 GetReserveAmmo() const { return ReserveAmmo; }

	/** Spare rounds are counted and a reload can run dry (data with MaxReserve). */
	bool HasLimitedReserve() const { return WeaponData && WeaponData->HasLimitedReserve(); }

	/** Adds spare rounds up to the data's MaxReserve; returns how many were taken. */
	int32 AddReserveAmmo(int32 Rounds);

	/** Sets the magazine (clamped to its size) and the spare rounds (clamped to the limit), e.g. a gun taken from a body. */
	void SetAmmo(int32 InMagazine, int32 InReserve);

	/** True once the holder died: the gun lies in the world and can be taken (UKochWeaponPickupSubsystem). */
	bool IsDropped() const { return bDropped; }

protected:

	/** The AI holder died: the gun becomes a pickup. */
	UFUNCTION()
	void OnHolderDied();

	/** Tube magazine: one round in, then the next or the end. */
	void ReloadOneRound();

	/** Ends a reload in progress without finishing it (firing a tube gun mid-reload). */
	void CancelReload();

	void BroadcastAmmo() const;

	/** Spare rounds (WeaponData->HasLimitedReserve). */
	int32 ReserveAmmo = 0;

	bool bDropped = false;

	/** Effects of this gun: its data's, else the ones shared by the first data-driven gun (enemies). Null: none yet. */
	const FKochGunEffects* GetEffects() const;

	/** First bounce of a spent case: brass tink. */
	UFUNCTION()
	void OnShellHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	/** The trigger went up after a string of rounds: smoke wisp. */
	void EndBurst();
};
