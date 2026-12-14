// See KochViewMotionComponent.h.

#include "Player/KochViewMotionComponent.h"
#include "Player/KochStanceComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "ShooterWeapon.h"
#include "Weapons/KochInventoryComponent.h"

UKochViewMotionComponent::UKochViewMotionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UKochViewMotionComponent::BeginPlay()
{
	Super::BeginPlay();

	Character = Cast<ACharacter>(GetOwner());
	if (!Character)
	{
		return;
	}

	Camera = Character->FindComponentByClass<UCameraComponent>();
	Stance = Character->FindComponentByClass<UKochStanceComponent>();
	Inventory = Character->FindComponentByClass<UKochInventoryComponent>();
	if (Camera)
	{
		RestLocation = Camera->GetRelativeLocation();

		// the sight and head sockets must be this frame's, or the aligned sight trembles while moving
		if (USceneComponent* Rig = Camera->GetAttachParent())
		{
			AddTickPrerequisiteComponent(Rig);
		}
	}

	Character->LandedDelegate.AddDynamic(this, &UKochViewMotionComponent::OnLanded);
}

void UKochViewMotionComponent::SetWeapon(AShooterWeapon* Weapon)
{
	if (HoldPivot && Weapon && Weapon != CurrentWeapon)
	{
		DrawAlpha = 0.0f; // a newly drawn gun comes up from below
	}
	CurrentWeapon = Weapon;
	bHasLastViewRotation = false;
	HandlingTarget = FVector::ZeroVector;   // a reload cut short by a switch must not leave the next gun dipped
	bBodyRig = Camera && Character && Camera->GetAttachParent() == Character->GetMesh();

	// after the controller has processed input, so a shot's jolt shows in the frame of the click
	if (AController* Controller = Character ? Character->GetController() : nullptr)
	{
		AddTickPrerequisiteActor(Controller);
	}

	// with no weapon the tick runs on until everything is back at rest
	SetComponentTickEnabled(true);
}

void UKochViewMotionComponent::SetHoldPivot(USceneComponent* Pivot)
{
	HoldPivot = Pivot;
	// parked at the low draw pose: a gun put on the pivot before the first tick must not appear at the eye
	HoldPose = FTransform(DrawRotation, DrawSight);
	DrawAlpha = 0.0f;
	if (HoldPivot)
	{
		HoldPivot->SetRelativeTransform(HoldPose);
	}
}

void UKochViewMotionComponent::SetExternalHoldPose(const FTransform* Pose)
{
	bExternalPose = Pose != nullptr;
	if (Pose)
	{
		ExternalPose = *Pose;
	}
}

void UKochViewMotionComponent::SetHandlingOffset(const FVector& OffsetCm, float Frequency)
{
	// clamped: the camera moves the same distance the other way, and beyond a few cm the world would be seen to shift
	HandlingTarget = OffsetCm.BoundToCube(MaxHandlingOffset);
	HandlingFrequency = FMath::Max(Frequency, 0.5f);
}

void UKochViewMotionComponent::AddHandlingJolt(const FVector& JoltCm)
{
	Handling = (Handling + JoltCm).BoundToCube(MaxHandlingOffset * 1.5f);
}

void UKochViewMotionComponent::NotifyFired(float KickCm)
{
	// a jump, not a ramp: the jolt of a shot is instant; the spring only brings it back
	const float Kick = KickCm >= 0.0f ? KickCm : FireKick;
	Impulse.X = FMath::Min(Impulse.X + Kick, Kick * 2.0);
}

void UKochViewMotionComponent::OnLanded(const FHitResult& Hit)
{
	if (CurrentWeapon && Character)
	{
		const float FallSpeed = FMath::Abs(Character->GetVelocity().Z);
		Impulse.Y = LandingDip * FMath::Clamp(FallSpeed / LandingReferenceSpeed, 0.2f, 1.5f);
	}
}

void UKochViewMotionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!Character || !Camera)
	{
		SetComponentTickEnabled(false);
		return;
	}

	const bool bHasWeapon = CurrentWeapon != nullptr;
	WeaponAlpha = FMath::FInterpTo(WeaponAlpha, bHasWeapon ? 1.0f : 0.0f, DeltaTime, 8.0f);

	const float AimAlpha = Stance ? Stance->GetAimAlpha() : 0.0f;
	const float Loose = MotionScale * FMath::Lerp(1.0f, AimMotionScale, AimAlpha);

	// sway: the weapon is left behind by a turn and catches up on a spring
	const FRotator ViewRotation = Character->GetViewRotation();
	double SwayTargetYaw = 0.0;
	double SwayTargetPitch = 0.0;
	if (bHasLastViewRotation && DeltaTime > UE_SMALL_NUMBER)
	{
		const double YawRate = FRotator::NormalizeAxis(ViewRotation.Yaw - LastViewRotation.Yaw) / DeltaTime;
		const double PitchRate = FRotator::NormalizeAxis(ViewRotation.Pitch - LastViewRotation.Pitch) / DeltaTime;
		SwayTargetYaw = FMath::Clamp<double>(YawRate * SwayPerDegreePerSecond, -MaxSway, MaxSway);
		SwayTargetPitch = FMath::Clamp<double>(PitchRate * SwayPerDegreePerSecond, -MaxSway, MaxSway);
	}
	LastViewRotation = ViewRotation;
	bHasLastViewRotation = true;
	FMath::SpringDamper(Sway.X, SwayRate.X, SwayTargetYaw, 0.0, DeltaTime, SwayFrequency, SwayDamping);
	FMath::SpringDamper(Sway.Y, SwayRate.Y, SwayTargetPitch, 0.0, DeltaTime, SwayFrequency, SwayDamping);

	// bob: one side-to-side swing per two steps, two up-down bounces in the same distance
	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	const float Speed = Character->GetVelocity().Size2D();
	const bool bOnFoot = Movement && Movement->IsMovingOnGround();
	BobAmount = FMath::FInterpTo(BobAmount, bOnFoot ? FMath::Min(Speed / JogReferenceSpeed, MaxBobScale) : 0.0f, DeltaTime, 6.0f);
	if (bOnFoot)
	{
		BobPhase = FMath::Fmod(BobPhase + Speed / StrideLength * UE_TWO_PI * DeltaTime, UE_TWO_PI);
	}
	const float BobSideNow = FMath::Sin(BobPhase) * BobSide * BobAmount;
	const float BobUpNow = FMath::Sin(BobPhase * 2.0f) * BobUp * BobAmount;

	// breathing is not reduced while aiming: it is what keeps a held aim from looking frozen
	BreathPhase = FMath::Fmod(BreathPhase + BreathFrequency * UE_TWO_PI * DeltaTime, UE_TWO_PI);
	const float Breath = FMath::Sin(BreathPhase) * BreathAmplitude * MotionScale;

	// shot jolt (X) and landing dip (Y) return to zero, critically damped
	FMath::SpringDamper(Impulse.X, ImpulseRate.X, 0.0, 0.0, DeltaTime, ImpulseFrequency, 1.0f);
	FMath::SpringDamper(Impulse.Y, ImpulseRate.Y, 0.0, 0.0, DeltaTime, ImpulseFrequency, 1.0f);

	// handling (reload dip, round-in jolt, throw), critically damped toward its target
	FMath::SpringDamper(Handling.X, HandlingRate.X, HandlingTarget.X, 0.0, DeltaTime, HandlingFrequency, 1.0f);
	FMath::SpringDamper(Handling.Y, HandlingRate.Y, HandlingTarget.Y, 0.0, DeltaTime, HandlingFrequency, 1.0f);
	FMath::SpringDamper(Handling.Z, HandlingRate.Z, HandlingTarget.Z, 0.0, DeltaTime, HandlingFrequency, 1.0f);

	// sprint carry: the gun comes down and in, out of the line of sight (arms rig or pivot; a body rig animates it)
	const bool bSprinting = Stance && Stance->IsSprinting() && (!bBodyRig || HoldPivot);
	SprintAlpha = FMath::FInterpTo(SprintAlpha, bSprinting ? 1.0f : 0.0f, DeltaTime, 7.0f);

	// where the weapon should appear to go, view space: X away from the eye, Y right, Z up
	const FVector MotionOffset(
		-Impulse.X + Handling.X,
		(BobSideNow - Sway.X) * Loose + Handling.Y,
		(BobUpNow - Sway.Y - Impulse.Y) * Loose + Breath + Handling.Z);

	if (HoldPivot)
	{
		UpdateHoldPivot(DeltaTime, AimAlpha, Loose, MotionOffset);
		return;
	}

	const FVector WeaponOffset = MotionOffset + SprintLower * SprintAlpha;

	// the camera goes the other way
	FVector CameraOffset = -WeaponOffset * WeaponAlpha;

	const USceneComponent* Rig = Camera->GetAttachParent();
	const FTransform RigSocket = Rig ? Rig->GetSocketTransform(Camera->GetAttachSocketName()) : Character->GetActorTransform();
	const FVector RestWorld = RigSocket.TransformPosition(RestLocation);
	const FQuat ViewQuat = ViewRotation.Quaternion();

	// aiming: put the eye on the sight line by cancelling the sight's offset from the view axis
	if (bHasWeapon && AimAlpha > 0.0f)
	{
		const FVector Sight = ViewQuat.UnrotateVector(CurrentWeapon->GetSightLocation() - RestWorld);
		const FVector Align(AimEyeRelief > 0.0f ? Sight.X - AimEyeRelief : 0.0, Sight.Y, Sight.Z);
		CameraOffset += Align * (AimAlpha * WeaponAlpha);
	}

	Camera->SetRelativeLocation(RigSocket.InverseTransformPosition(RestWorld + ViewQuat.RotateVector(CameraOffset)));

	// nothing in hand and everything settled: back to the exact rest pose, stop ticking
	if (!bHasWeapon && WeaponAlpha < 1.e-3f)
	{
		WeaponAlpha = 0.0f;
		Sway = SwayRate = Impulse = ImpulseRate = FVector2D::ZeroVector;
		Handling = HandlingRate = HandlingTarget = FVector::ZeroVector;
		Camera->SetRelativeLocation(RestLocation);
		SetComponentTickEnabled(false);
	}
}

void UKochViewMotionComponent::UpdateHoldPivot(float DeltaTime, float AimAlpha, float Loose, const FVector& MotionOffset)
{
	const bool bHasWeapon = CurrentWeapon != nullptr;
	// the raise takes the weapon's own draw time; holstering lowers it out of view over the holster time
	const bool bLowering = bHasWeapon && Inventory && Inventory->GetHandsState() == EKochHandsState::Holstering;
	const float Seconds = FMath::Max(bHasWeapon ? (bLowering ? CurrentWeapon->GetHolsterTime() : CurrentWeapon->GetDrawTime()) : DrawTime, DrawTime);
	DrawAlpha = bHasWeapon ? FMath::Clamp(DrawAlpha + DeltaTime / Seconds * (bLowering ? -1.0f : 1.0f), 0.0f, 1.0f) : 0.0f;
	ReloadAlpha = FMath::FInterpTo(ReloadAlpha, bHasWeapon && CurrentWeapon->IsReloading() ? 1.0f : 0.0f, DeltaTime, 7.0f);

	// base pose: hip -> aimed, then sprint carry (not while aiming), reload tilt, and the draw raise on top
	FVector Sight = FMath::Lerp(HipSight, AimSight, AimAlpha);
	FQuat Rotation = FQuat::Identity;
	const float Sprint = SprintAlpha * (1.0f - AimAlpha);
	Sight = FMath::Lerp(Sight, SprintSight, Sprint);
	Rotation = FQuat::Slerp(Rotation, SprintRotation.Quaternion(), Sprint);
	Sight = FMath::Lerp(Sight, ReloadSight, ReloadAlpha);
	Rotation = FQuat::Slerp(Rotation, ReloadRotation.Quaternion(), ReloadAlpha);
	const float Draw = FMath::SmoothStep(0.0f, 1.0f, DrawAlpha);
	Sight = FMath::Lerp(DrawSight, Sight, Draw);
	Rotation = FQuat::Slerp(DrawRotation.Quaternion(), Rotation, Draw);

	// motion: the same offsets the camera mode uses, plus the muzzle lagging a turn and climbing on a shot
	const FRotator Turn(
		Impulse.X * KickPitchPerCm - Sway.Y * SwayDegreesPerCm * Loose,
		-Sway.X * SwayDegreesPerCm * Loose,
		0.0);
	HoldPose = FTransform(Rotation * Turn.Quaternion(), Sight + MotionOffset);
	if (bExternalPose)
	{
		// authored clips carry the hold, walk, recoil and reload motion; only the look sway is ours
		const FRotator LookSway(-Sway.Y * SwayDegreesPerCm * Loose, -Sway.X * SwayDegreesPerCm * Loose, 0.0);
		HoldPose = FTransform(ExternalPose.GetRotation() * LookSway.Quaternion(), ExternalPose.GetLocation());
	}
	HoldPivot->SetRelativeTransform(HoldPose);
	Camera->SetRelativeLocation(RestLocation);

	if (!bHasWeapon && WeaponAlpha < 1.e-3f)
	{
		WeaponAlpha = 0.0f;
		Sway = SwayRate = Impulse = ImpulseRate = FVector2D::ZeroVector;
		Handling = HandlingRate = HandlingTarget = FVector::ZeroVector;
		SetComponentTickEnabled(false);
	}
}
