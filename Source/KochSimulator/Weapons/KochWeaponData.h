// Everything that makes one gun that gun: fire modes, rate, magazine, ballistics, zone damage, recoil, audio layers,
// anims, kill-feed icon. One asset per weapon (DA_Weapon_*). Read by AShooterWeapon (ApplyWeaponData), the player
// inventory (draw/holster times), UKochGunAudioSubsystem (sound layers) and the view components (kick, punch).
// Enemy guns without an asset keep their Blueprint values (hitscan path unchanged).

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Combat/KochCombatTypes.h"
#include "Player/KochEquippable.h"
#include "KochWeaponData.generated.h"

class AController;
class UAnimInstance;
class UAnimMontage;
class USoundBase;
class UTexture2D;
class UMaterialInterface;
class UStaticMesh;

/** Trigger behaviour; a weapon cycles through the modes listed in its data (key B). */
UENUM(BlueprintType)
enum class EKochFireMode : uint8
{
	Semi,
	Burst,
	Auto
};

/** Layered shot: close crack + mechanical action at the gun, plus a tail that follows the space it is fired in. */
USTRUCT(BlueprintType)
struct FKochGunSounds
{
	GENERATED_BODY()

	/** Muzzle blast as heard at the gun (3D at the muzzle, long attenuation). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Shot")
	TObjectPtr<USoundBase> Close;

	/** Low-end punch layered under Close: the chest thump of the blast (optional). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Shot")
	TObjectPtr<USoundBase> Punch;

	/** Bolt, spring and brass of the action; short range, so only the shooter and people nearby hear it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Shot")
	TObjectPtr<USoundBase> Mechanical;

	/** Open-air tail: slapback off distant facades, long decay. Faded by how open the shooter's surroundings are. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Shot")
	TObjectPtr<USoundBase> TailOutdoor;

	/** Corridor / room tail: dense early reflections, short bright decay. Faded by how enclosed the shooter is. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Shot")
	TObjectPtr<USoundBase> TailIndoor;

	/** Trigger pulled on an empty chamber. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling")
	TObjectPtr<USoundBase> DryFire;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling")
	TObjectPtr<USoundBase> Reload;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling")
	TObjectPtr<USoundBase> Draw;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling")
	TObjectPtr<USoundBase> Holster;

	/** Fire-mode selector click. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling")
	TObjectPtr<USoundBase> Selector;

	/** One round pushed into a tube magazine (bReloadOneByOne guns). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling")
	TObjectPtr<USoundBase> ReloadRound;

	/** Spare rounds picked up. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling")
	TObjectPtr<USoundBase> AmmoPickup;

	/** Spent case landing (first bounce of each case). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling")
	TObjectPtr<USoundBase> ShellTink;
};

/** What a shot looks like: muzzle flash sprite, smoke after a burst, and the occasional tracer. */
USTRUCT(BlueprintType)
struct FKochGunEffects
{
	GENERATED_BODY()

	/** Additive flash sprites; one is picked at random per shot (with a random size), shown for MuzzleFlashTime. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Muzzle")
	TArray<TObjectPtr<UMaterialInterface>> MuzzleFlashes;

	/** Flash sprite size range (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Muzzle")
	FVector2D MuzzleFlashSize = FVector2D(14.0, 24.0);

	/** Wisp of smoke at the muzzle after a burst of SmokeAfterShots rounds or more (scalar param StartTime is set). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Muzzle")
	TObjectPtr<UMaterialInterface> Smoke;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Muzzle", meta=(ClampMin=1))
	int32 SmokeAfterShots = 3;

	/** Unlit HDR streak; every TracerEvery-th round (0: none). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tracer")
	TObjectPtr<UMaterialInterface> Tracer;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tracer", meta=(ClampMin=0))
	int32 TracerEvery = 0;

	/** Unit streak shape: a 100 cm cylinder along Z (the engine cylinder), scaled to TracerLength x TracerWidth. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tracer")
	TObjectPtr<UStaticMesh> TracerMesh;

	/** Streak length and thickness (cm). Short and thin: a glint, not a laser. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tracer", meta=(Units="cm"))
	float TracerLength = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tracer", meta=(Units="cm"))
	float TracerWidth = 0.6f;
};

/** How the gun sits on a body (true first person and third person): socket on the hand and the offset from it. */
USTRUCT(BlueprintType)
struct FKochWeaponGrip
{
	GENERATED_BODY()

	/** Body socket / bone the gun's world mesh attaches to; the first one that exists on the body is used. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Grip")
	TArray<FName> HandSockets = { FName("weapon_r"), FName("HandGrip_R") };

	/** Gun mesh relative to that socket (cm, degrees). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Grip")
	FTransform Offset;

	/** Where the left hand holds the gun, relative to the gun mesh when it has no "LeftHandIK" socket (cm, degrees). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Grip")
	FTransform LeftHand = FTransform(FVector(25.0, 0.0, 2.0));

	/** True first person: where the right hand's middle knuckle sits on the pistol grip, gun mesh space (cm). Zero: the
	 *  hand keeps the clip's hold from HandSockets. The hand's angle comes from UKochPlayerAnimInstance. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Grip")
	FVector RightKnuckle = FVector::ZeroVector;

	/** Surfaces the fingers close on (true first person), gun mesh space: the handguard round the bore line and the
	 *  pistol grip, each a cylinder (centre and axis in cm / unit vector, radius in cm). Radius 0: fingers keep the clip. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Grip")
	FVector HandguardCentre = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Grip", meta=(Units="cm"))
	float HandguardRadius = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Grip")
	FVector PistolGripCentre = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Grip")
	FVector PistolGripAxis = FVector(0.0, 0.0, -1.0);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Grip", meta=(Units="cm"))
	float PistolGripRadius = 0.0f;

	/** The trigger, gun mesh space (cm): the right index finger closes on it instead of the grip. Zero: no trigger finger. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Grip")
	FVector TriggerPoint = FVector::ZeroVector;
};

/** Procedural first-person handling for guns without (enough) clips: the weapon dips and shifts during a reload,
 *  and each round pushed in gives a small jolt. View space, cm: X away from the eye, Y right, Z up. Zero = off. */
USTRUCT(BlueprintType)
struct FKochHandlingMotion
{
	GENERATED_BODY()

	/** Where the weapon sits while the reload runs (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling")
	FVector ReloadOffset = FVector::ZeroVector;

	/** Jolt per round pushed in (cm, applied as an impulse that springs back). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling")
	FVector RoundJolt = FVector::ZeroVector;

	/** Spring rate of the offset (Hz); lower = heavier gun. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling", meta=(ClampMin=0.5, ClampMax=20))
	float Frequency = 4.0f;
};

UCLASS(BlueprintType)
class KOCHSIMULATOR_API UKochWeaponData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:

	UKochWeaponData();

	/** Player-facing name (String Table later). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Identity")
	FText DisplayName;

	/** Inventory slot the weapon goes into. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Identity")
	EKochItemSlot Slot = EKochItemSlot::Primary;

	/** Selectable modes in selector order; the first is the one the weapon starts in. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Fire")
	TArray<EKochFireMode> FireModes;

	/** Cyclic rate. AK-type rifle: ~600. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Fire", meta=(ClampMin=30, ClampMax=1500, Units="RPM"))
	float RoundsPerMinute = 600.0f;

	/** Rounds per trigger pull in Burst mode. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Fire", meta=(ClampMin=2, ClampMax=6))
	int32 BurstCount = 3;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ammo", meta=(ClampMin=1, ClampMax=200))
	int32 MagazineSize = 30;

	/** Seconds until the new magazine is in; firing is blocked meanwhile. bReloadOneByOne: seconds per round. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ammo", meta=(ClampMin=0.1, ClampMax=10, Units="s"))
	float ReloadTime = 2.4f;

	/** Tube magazine (pump shotgun): rounds go in one at a time; pulling the trigger with one in stops the reload and fires. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ammo")
	bool bReloadOneByOne = false;

	/** bReloadOneByOne: seconds before the first round goes in (bring the gun up to the loading port). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ammo", meta=(ClampMin=0, ClampMax=3, Units="s", EditCondition="bReloadOneByOne"))
	float ReloadStartTime = 0.35f;

	/** Spare rounds carried at the start. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ammo", meta=(ClampMin=0))
	int32 StartingReserve = 0;

	/** Most spare rounds the hero can carry for this gun. 0 = no limit and no tracking (reloads never run dry). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ammo", meta=(ClampMin=0))
	int32 MaxReserve = 0;

	/** Pellets per shot (12-gauge 00 buck: 9); each one is a simulated bullet with Bullet.Damage. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics", meta=(ClampMin=1, ClampMax=16))
	int32 Pellets = 1;

	/** Cone half-angle the pellets spread in around the aimed (already spread) direction. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics", meta=(ClampMin=0, ClampMax=15, Units="Degrees"))
	float PelletSpread = 0.0f;

	/** Weapon dip / per-round jolt where there is no clip for it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation")
	FKochHandlingMotion Handling;

	/** True first person: the body plays these on its UpperBody slot instead of the arms-rig montages above. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation|Body")
	TObjectPtr<UAnimMontage> BodyFireMontage;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation|Body")
	TObjectPtr<UAnimMontage> BodyReloadMontage;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation|Body")
	TObjectPtr<UAnimMontage> BodyDrawMontage;

	/** Attachment to the hero's body (true first person) and the left-hand grip for IK. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation")
	FKochWeaponGrip Grip;

	/** Muzzle flash, smoke, tracers. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effects")
	FKochGunEffects Effects;

	/** Seconds from the slot key to the first possible shot (raise from the hip/sling). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling", meta=(ClampMin=0, ClampMax=3, Units="s"))
	float DrawTime = 0.55f;

	/** Seconds to put it away before the next item can come up. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Handling", meta=(ClampMin=0, ClampMax=3, Units="s"))
	float HolsterTime = 0.4f;

	/** Round fired: muzzle velocity (cm/s), torso damage at full energy, gravity scale (drop), penetration, impact effects. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	FKochBulletSpec Bullet;

	/** Weapon-specific zone factor on top of the victim's own zone multipliers (UKochHealthComponent). Missing zone = 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
	TMap<EKochHitZone, float> ZoneDamageScale;

	/** Aim recoil (climb, recovery) and spread growth per shot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil")
	FKochRecoilSpec Recoil;

	/** Resting cone half-angle from the hip (degrees); aiming and stance scale it (UKochStanceComponent). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil", meta=(ClampMin=0, ClampMax=15, Units="Degrees"))
	float HipSpread = 1.0f;

	/** How far the weapon jolts back toward the eye per shot (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil", meta=(ClampMin=0, ClampMax=5, Units="cm"))
	float ViewKick = 1.2f;

	/** Scale of the rotational camera punch per shot (1 = rifle, about 0.6 degrees peak). Visual only, the aim does not move. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil", meta=(ClampMin=0, ClampMax=3))
	float CameraPunch = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Audio")
	FKochGunSounds Sounds;

	/** Arms / body anim Blueprints while this weapon is in hand (none: keep the weapon Blueprint's). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation")
	TSubclassOf<UAnimInstance> FirstPersonAnimClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation")
	TSubclassOf<UAnimInstance> ThirdPersonAnimClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation")
	TObjectPtr<UAnimMontage> FireMontage;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation")
	TObjectPtr<UAnimMontage> ReloadMontage;

	/** Raise into view; played reversed for the holster when HolsterMontage is empty. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation")
	TObjectPtr<UAnimMontage> DrawMontage;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation")
	TObjectPtr<UAnimMontage> HolsterMontage;

	/** White silhouette shown in the kill feed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UI")
	TObjectPtr<UTexture2D> KillFeedIcon;

	/** AI hearing of the shot: loudness and range (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Perception", meta=(ClampMin=0))
	float ShotLoudness = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Perception", meta=(ClampMin=0, Units="cm"))
	float ShotNoiseRange = 5000.0f;

	/** Seconds between rounds at RoundsPerMinute. */
	float GetRefireInterval() const { return 60.0f / FMath::Max(RoundsPerMinute, 1.0f); }

	/** Spare rounds are counted (MaxReserve set). */
	bool HasLimitedReserve() const { return MaxReserve > 0; }

	/** Zone factor of this weapon (1 when the zone is not listed). */
	float GetZoneScale(EKochHitZone Zone) const;

	/** Zone factor of the weapon the instigator's pawn holds right now (1 without a data-driven weapon). For damage handlers. */
	static float GetZoneDamageScale(const AController* Instigator, EKochHitZone Zone);
};
