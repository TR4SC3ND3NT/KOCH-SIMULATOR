// View recoil for the player: each shot kicks the aim up, most of the climb settles back unless the player pulls down first.
// Owner: AShooterCharacter (fed by AShooterWeapon through IShooterWeaponHolder::AddWeaponKick). Also holds the fire camera shake.
// Model after CrystalVapor/UE5-CrystalRecoil (MIT, github.com/CrystalVapor/UE5-CrystalRecoil): persistent aim kick,
// delayed partial recovery, player compensation counted against the recovery. Re-written here, no code copied.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Shakes/DefaultCameraShakeBase.h"
#include "Combat/KochCombatTypes.h"
#include "KochRecoilComponent.generated.h"

class APlayerController;

/** Short, small Perlin shake played per shot (the hands' tremor). Rotation stays under half a degree (motion sickness). */
UCLASS()
class KOCHSIMULATOR_API UKochFireCameraShake : public UDefaultCameraShakeBase
{
	GENERATED_BODY()

public:

	UKochFireCameraShake(const FObjectInitializer& ObjectInitializer);
};

/** Per-shot camera punch: one sharp up-and-back snap, back at rest after 50 ms with no overshoot. Visual only (the aim does not move);
 *  scaled per weapon by UKochWeaponData::CameraPunch. Peak at scale 1: ~0.75 degrees pitch, ~0.8 cm back. */
UCLASS()
class KOCHSIMULATOR_API UKochCameraPunchShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:

	UKochCameraPunchShake(const FObjectInitializer& ObjectInitializer);
};

UCLASS(ClassGroup=(Koch), meta=(BlueprintSpawnableComponent))
class KOCHSIMULATOR_API UKochRecoilComponent : public UActorComponent
{
	GENERATED_BODY()

public:

	UKochRecoilComponent();

	/** One shot fired: part of the kick lands on this frame's view, the rest follows; plays the punch and the shake.
	 *  PunchScale: the weapon's camera punch (1 = rifle). */
	void AddKick(const FKochRecoilSpec& Recoil, float PunchScale = 1.0f);

	/** Ticks only while a kick or its recovery is in progress. */
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:

	/** How fast a queued kick reaches the view (1/s). 30: most of it within two frames at 60 fps, never a one-frame snap. */
	UPROPERTY(EditAnywhere, Category="Recoil", meta=(ClampMin=1))
	float KickSpeed = 30.0f;

	/** Share of each kick applied at once, in the frame of the shot (the rest eases in at KickSpeed). */
	UPROPERTY(EditAnywhere, Category="Recoil", meta=(ClampMin=0, ClampMax=1))
	float ImmediateKick = 0.5f;

	/** Rotational punch per shot (none: no punch). */
	UPROPERTY(EditAnywhere, Category="Recoil")
	TSubclassOf<UCameraShakeBase> PunchShake;

	/** Camera shake per shot (none: no shake). */
	UPROPERTY(EditAnywhere, Category="Recoil")
	TSubclassOf<UCameraShakeBase> FireShake;

	/** Scales the fire shake; the place for a "camera motion" setting. 0 turns it off. */
	UPROPERTY(EditAnywhere, Category="Recoil", meta=(ClampMin=0, ClampMax=2))
	float ShakeScale = 1.0f;

private:

	void Stop();

	/** Counts what the player did to the view since the last write against the recovery (pulling down is recovery). */
	void AccountPlayerInput(const FRotator& Rotation);

	/** Adds Step (degrees: X pitch, Y yaw) to Rotation, writes it as the control rotation and remembers it. */
	void ApplyStep(APlayerController* Player, FRotator Rotation, const FVector2D& Step);

	/** Degrees still to be added to the view: X pitch (up), Y yaw. */
	FVector2D PendingKick = FVector2D::ZeroVector;

	/** Degrees of applied kick that will be taken back. */
	FVector2D Recoverable = FVector2D::ZeroVector;

	/** Control rotation as this component last wrote it; the difference to the next frame is the player's own input. */
	FRotator LastControlRotation = FRotator::ZeroRotator;

	bool bHasLastControlRotation = false;

	/** Seconds since the last shot. */
	float TimeSinceShot = 0.0f;

	/** Recovery settings of the weapon that fired last. */
	float RecoveryFraction = 0.0f;
	float RecoveryDelay = 0.0f;
	float RecoverySpeed = 1.0f;
};
