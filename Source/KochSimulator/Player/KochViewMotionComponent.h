// First-person weapon motion without touching the anim Blueprints: sight alignment when aiming, look sway, walk bob,
// landing dip, breathing and a visual kick per shot. Owner: AShooterCharacter.
// How: the template camera rides the first-person rig's head socket, so arms and weapon cannot be offset by moving the
// rig. Instead the camera is shifted a few centimetres inside the rig; on screen that is the weapon moving the opposite
// way, while the world view shifts by the same few centimetres (not noticeable). Translation only: rotating the camera
// would swing the world, which is recoil's job (UKochRecoilComponent).
// Sway and bob amplitudes follow the usual motion-comfort advice: on the weapon, not the camera, a few centimetres at most.
// True first person (UKochTrueFirstPersonComponent): the gun sits on a pivot under the camera instead, and this component
// poses that pivot (hip / aim / sprint / reload / draw plus the motion above); the camera stays put and the body's arms
// reach the gun by IK (UKochPlayerAnimInstance). The pivot's origin is the gun's sight, its X axis the bore.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "KochViewMotionComponent.generated.h"

class ACharacter;
class AShooterWeapon;
class UCameraComponent;
class UKochStanceComponent;
class UKochInventoryComponent;
class USceneComponent;
struct FHitResult;

UCLASS(ClassGroup=(Koch), meta=(BlueprintSpawnableComponent))
class KOCHSIMULATOR_API UKochViewMotionComponent : public UActorComponent
{
	GENERATED_BODY()

public:

	UKochViewMotionComponent();

	/** Weapon in hand (null: none or holstered). Motion runs only with a weapon out, then blends back to rest. */
	void SetWeapon(AShooterWeapon* Weapon);

	/** A shot was fired: the weapon jolts back toward the eye by KickCm (negative: FireKick). */
	void NotifyFired(float KickCm = -1.0f);

	/** Procedural handling where there is no clip: the weapon eases to OffsetCm (view space: X away, Y right, Z up) at
	 *  Frequency Hz and stays there until set back to zero (reload dip). */
	void SetHandlingOffset(const FVector& OffsetCm, float Frequency = 4.0f);

	/** Instant handling displacement that springs back (round pushed in, off-hand throw). */
	void AddHandlingJolt(const FVector& JoltCm);

	/** True first person: pose this pivot (child of the camera) instead of offsetting the camera. Null: camera mode. */
	void SetHoldPivot(USceneComponent* Pivot);

	/** Pivot pose for this frame relative to the camera (valid in pivot mode), for the arm IK's prediction. */
	FTransform GetHoldPose() const { return HoldPose; }

	/** Authored animation drives the pivot (camera space; null: back to the procedural hold). Only the look sway is added. */
	void SetExternalHoldPose(const FTransform* Pose);

	/** Ticks while a weapon is out or an offset is still settling; after the first-person rig so its sockets are current. */
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:

	virtual void BeginPlay() override;

	/** Scales sway, bob, landing and breathing (not the sight alignment). The place for a "weapon motion" setting. */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(ClampMin=0, ClampMax=2))
	float MotionScale = 1.0f;

	/** Sway, bob and landing while fully aimed, as a share of the hip amount. */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(ClampMin=0, ClampMax=1))
	float AimMotionScale = 0.25f;

	/** While aiming, how far in front of the eye the sight sits (cm). 0 keeps the hip distance. */
	UPROPERTY(EditAnywhere, Category="Aim", meta=(ClampMin=0, Units="cm"))
	float AimEyeRelief = 0.0f;

	/** Weapon lag per degree-per-second of turning (cm). */
	UPROPERTY(EditAnywhere, Category="Sway", meta=(ClampMin=0))
	float SwayPerDegreePerSecond = 0.006f;

	UPROPERTY(EditAnywhere, Category="Sway", meta=(ClampMin=0, Units="cm"))
	float MaxSway = 0.8f;

	/** Spring that carries the sway: Hz and damping ratio (0.9: no visible swing-back after a turn; a heavy gun, not a wobbly one). */
	UPROPERTY(EditAnywhere, Category="Sway", meta=(ClampMin=0.1))
	float SwayFrequency = 7.0f;

	UPROPERTY(EditAnywhere, Category="Sway", meta=(ClampMin=0.1, ClampMax=2))
	float SwayDamping = 0.9f;

	/** Side-to-side and up-down bob at JogReferenceSpeed (cm). */
	UPROPERTY(EditAnywhere, Category="Bob", meta=(ClampMin=0, Units="cm"))
	float BobSide = 0.2f;

	UPROPERTY(EditAnywhere, Category="Bob", meta=(ClampMin=0, Units="cm"))
	float BobUp = 0.15f;

	/** Ground covered by one left-right bob cycle (two steps). */
	UPROPERTY(EditAnywhere, Category="Bob", meta=(ClampMin=10, Units="cm"))
	float StrideLength = 190.0f;

	/** Ground speed at which the bob has the amplitudes above; it scales with speed up to MaxBobScale. */
	UPROPERTY(EditAnywhere, Category="Bob", meta=(ClampMin=1, Units="cm/s"))
	float JogReferenceSpeed = 400.0f;

	UPROPERTY(EditAnywhere, Category="Bob", meta=(ClampMin=0))
	float MaxBobScale = 1.3f;

	/** Weapon dip for a hard landing (cm), reached at LandingReferenceSpeed of fall speed. */
	UPROPERTY(EditAnywhere, Category="Landing", meta=(ClampMin=0, Units="cm"))
	float LandingDip = 1.2f;

	UPROPERTY(EditAnywhere, Category="Landing", meta=(ClampMin=1, Units="cm/s"))
	float LandingReferenceSpeed = 700.0f;

	/** Up-down drift of a held weapon (cm) and its rate (Hz). */
	UPROPERTY(EditAnywhere, Category="Breathing", meta=(ClampMin=0, Units="cm"))
	float BreathAmplitude = 0.05f;

	UPROPERTY(EditAnywhere, Category="Breathing", meta=(ClampMin=0))
	float BreathFrequency = 0.25f;

	/** How far the weapon jolts toward the eye per shot (cm). */
	UPROPERTY(EditAnywhere, Category="Fire", meta=(ClampMin=0, Units="cm"))
	float FireKick = 1.0f;

	/** Spring of the jolt, the landing dip and the return to rest: Hz. */
	UPROPERTY(EditAnywhere, Category="Fire", meta=(ClampMin=0.1))
	float ImpulseFrequency = 9.0f;

	/** Where the gun sits while sprinting, view space (cm: X away, Y right, Z up): lowered and pulled in. Arms rig only. */
	UPROPERTY(EditAnywhere, Category="Handling")
	FVector SprintLower = FVector(-2.0, -2.5, -5.0);

	/** Pivot mode: where the gun's sight sits in view space (cm: X away from the eye, Y right, Z up). The bore is
	 *  parallel to the view, so the gun points at the screen centre. */
	UPROPERTY(EditAnywhere, Category="Hold")
	FVector HipSight = FVector(30.0, 9.0, -9.0);

	/** Aimed: the sight on the view axis, this far in front of the eye. */
	UPROPERTY(EditAnywhere, Category="Hold")
	FVector AimSight = FVector(36.0, 0.0, 0.0);

	/** Sprint carry: sight position and gun rotation (degrees; pitch down, yaw across the body, roll canted). */
	UPROPERTY(EditAnywhere, Category="Hold")
	FVector SprintSight = FVector(30.0, 5.0, -10.0);

	UPROPERTY(EditAnywhere, Category="Hold")
	FRotator SprintRotation = FRotator(-12.0, -24.0, -15.0);

	/** While the magazine is changed: brought in, tilted up and rolled so the magazine well faces the left hand. */
	UPROPERTY(EditAnywhere, Category="Hold")
	FVector ReloadSight = FVector(30.0, 3.0, -5.0);

	UPROPERTY(EditAnywhere, Category="Hold")
	FRotator ReloadRotation = FRotator(18.0, 10.0, 40.0);

	/** Where a drawn gun comes up from and a holstered one goes down to (sight position, rotation), and the shortest
	 *  raise or lowering (s); the weapon's draw and holster times are used when longer. */
	UPROPERTY(EditAnywhere, Category="Hold")
	FVector DrawSight = FVector(22.0, 10.0, -30.0);

	UPROPERTY(EditAnywhere, Category="Hold")
	FRotator DrawRotation = FRotator(-45.0, 12.0, -15.0);

	UPROPERTY(EditAnywhere, Category="Hold", meta=(ClampMin=0.05, Units="s"))
	float DrawTime = 0.35f;

	/** Muzzle climb per cm of shot jolt, and gun turn per cm of look sway (degrees). */
	UPROPERTY(EditAnywhere, Category="Hold", meta=(ClampMin=0))
	float KickPitchPerCm = 2.5f;

	UPROPERTY(EditAnywhere, Category="Hold", meta=(ClampMin=0))
	float SwayDegreesPerCm = 2.0f;

	/** Largest handling offset per axis (cm). */
	UPROPERTY(EditAnywhere, Category="Handling", meta=(ClampMin=0, Units="cm"))
	float MaxHandlingOffset = 6.0f;

private:

	UFUNCTION()
	void OnLanded(const FHitResult& Hit);

	/** Pivot mode's half of the tick: poses HoldPivot from the blends and this frame's motion offset (view space, cm). */
	void UpdateHoldPivot(float DeltaTime, float AimAlpha, float Loose, const FVector& MotionOffset);

	UPROPERTY(Transient)
	TObjectPtr<ACharacter> Character;

	UPROPERTY(Transient)
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(Transient)
	TObjectPtr<UKochStanceComponent> Stance;

	UPROPERTY(Transient)
	TObjectPtr<UKochInventoryComponent> Inventory;

	UPROPERTY(Transient)
	TObjectPtr<AShooterWeapon> CurrentWeapon;

	/** Camera location inside the rig as the template placed it. */
	FVector RestLocation = FVector::ZeroVector;

	/** 0 with no weapon, 1 with one in hand; everything but the rest pose is scaled by it. */
	float WeaponAlpha = 0.0f;

	/** Sway offset and its rate, view space (Y right, Z up), cm. */
	FVector2D Sway = FVector2D::ZeroVector;
	FVector2D SwayRate = FVector2D::ZeroVector;

	/** Jolt (X, toward the eye) and landing dip (Z) and their rates, cm. */
	FVector2D Impulse = FVector2D::ZeroVector;
	FVector2D ImpulseRate = FVector2D::ZeroVector;

	/** Handling offset (view space: X away from the eye, Y right, Z up, cm), its rate and target. */
	FVector Handling = FVector::ZeroVector;
	FVector HandlingRate = FVector::ZeroVector;
	FVector HandlingTarget = FVector::ZeroVector;
	float HandlingFrequency = 4.0f;

	/** 0..1 sprint carry blend. */
	float SprintAlpha = 0.0f;

	/** The camera sits in a full body (true first person): body animation does the carry poses. */
	bool bBodyRig = false;

	/** Pivot mode (see SetHoldPivot) and the pose it was given this frame. */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> HoldPivot;

	FTransform HoldPose = FTransform::Identity;

	/** Authored pivot pose for this frame (see SetExternalHoldPose). */
	FTransform ExternalPose = FTransform::Identity;
	bool bExternalPose = false;

	/** 0..1: draw raise and reload pose blends. */
	float DrawAlpha = 1.0f;
	float ReloadAlpha = 0.0f;

	/** Radians along the stride cycle. */
	float BobPhase = 0.0f;

	/** 0 standing still, 1 at jog speed; smoothed so the bob fades in and out. */
	float BobAmount = 0.0f;

	float BreathPhase = 0.0f;

	FRotator LastViewRotation = FRotator::ZeroRotator;
	bool bHasLastViewRotation = false;
};
