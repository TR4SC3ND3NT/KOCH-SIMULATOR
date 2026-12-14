// Anim instance of the hero's true-first-person body (ABP_KochPlayer_Rifle / _Pistol: duplicates of the enemy Lyra
// graphs reparented here by Scripts/Unreal/story/setup_hero_true_fp.py). Everything UKochEnemyAnimInstance gives the
// enemy graph (speed, direction, crouch, air, aim pitch/yaw from the control rotation, so the gun points where the
// player looks) plus player state for graph additions (aiming, sprinting, weapon out, left-hand IK weight) and jump /
// landing one-shots, since the enemy graph has no jump states. Owner: R4.
// Arm IK (true first person): the gun is placed by the camera (UKochTrueFirstPersonComponent / UKochViewMotionComponent),
// not by the clips. After the graph runs, the proxy moves the right hand to the gun's grip and the left hand to where
// the clip had it relative to the clip's gun (so reload and handling clips still drive the left hand), two-bone IK each.

#pragma once

#include "CoreMinimal.h"
#include "AI/KochEnemyAnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "KochPlayerAnimInstance.generated.h"

class UKochStanceComponent;
class UKochTrueFirstPersonComponent;

/** Arm IK input, written on the game thread each update, read by the proxy when the pose is evaluated. */
struct FKochArmIK
{
	/** Gun mesh in body component space, and the gun relative to the hand_r bone. */
	FTransform GunCS = FTransform::Identity;
	FTransform GunRelHand = FTransform::Identity;
	/** Elbow hint directions in component space (down and out). */
	FVector RightPole = FVector(0.0, 0.0, -1.0);
	FVector LeftPole = FVector(0.0, 0.0, -1.0);
	/** Where the left hand's knuckles hold the gun (gun space, cm), and how much that wins over the clip's grip
	 *  (0 while an upper-body clip such as the reload moves the hand). The hand's rotation always comes from the clip. */
	FVector LeftGrip = FVector::ZeroVector;
	float LeftGripAlpha = 0.0f;
	/** Wanted finger and palm directions of the left hand, component space (unit vectors). */
	FVector LeftFingers = FVector::ForwardVector;
	FVector LeftPalm = FVector::UpVector;
	float ForearmTwistShare = 0.7f;
	/** Right hand on the pistol grip (gun space knuckle point, component-space finger and palm directions). */
	FVector RightGrip = FVector::ZeroVector;
	FVector RightFingers = FVector::ForwardVector;
	FVector RightPalm = FVector::LeftVector;
	bool bRightGrip = false;
	float Alpha = 0.0f;
	/** Finger wrap cylinders in component space (radius 0 = off) and how much the wrap applies (follows LeftGripAlpha). */
	FVector LeftWrapCentre = FVector::ZeroVector;
	FVector LeftWrapAxis = FVector::ForwardVector;
	float LeftWrapRadius = 0.0f;
	FVector RightWrapCentre = FVector::ZeroVector;
	FVector RightWrapAxis = FVector::DownVector;
	float RightWrapRadius = 0.0f;
	/** Trigger (component space; axis across the gun) for the right index finger, and the left thumb's direction. */
	FVector TriggerCentre = FVector::ZeroVector;
	FVector TriggerAxis = FVector::RightVector;
	bool bTrigger = false;
	FVector LeftThumb = FVector::ZeroVector;
	/** Fingers fitted to this gun (KochGrip): joints relative to each hand, replayed after the arm IK (empty: none). */
	TArray<FName> LeftBakeBones;
	TArray<FTransform> LeftBake;
	TArray<FName> RightBakeBones;
	TArray<FTransform> RightBake;
	float LeftBakeAlpha = 0.0f;
	/** The firing hand moved this far (gun space, cm) to keep its palm out of the gun (clip-hold mode only). */
	FVector RightPalmOffset = FVector::ZeroVector;
	/** Hands keep the clip's (animator-authored) angle on the gun; only their position moves onto this gun's grips. */
	bool bClipHandAngles = true;
	/** Authored first-person clips drive the hands (component space) and fingers (relative to each hand). */
	bool bAuthored = false;
	FTransform AuthoredHandR = FTransform::Identity;
	FTransform AuthoredHandL = FTransform::Identity;
	TArray<FName> AuthoredFingerBones;
	TArray<FTransform> AuthoredFingers;
};

USTRUCT()
struct FKochPlayerAnimInstanceProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FKochPlayerAnimInstanceProxy() = default;
	explicit FKochPlayerAnimInstanceProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	FKochArmIK ArmIK;

protected:
	/** Main graph first, then the arm IK on its output pose (linked layers evaluate normally). */
	virtual bool Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* InRootNode) override;

private:
	void ApplyArmIK(FPoseContext& Output) const;

	/** Closes each finger of a hand on a cylinder (after the arm IK): see WrapFinger in the .cpp. Fallback until baked. */
	void WrapFingers(FPoseContext& Output) const;

	/** Replays the fingers fitted to the gun's geometry (FKochArmIK::LeftBake / RightBake) relative to the placed hands. */
	void ApplyBakedFingers(FPoseContext& Output) const;

	/** Copies the authored fingers (relative to their hand) onto the placed hands. */
	void ApplyAuthoredFingers(FPoseContext& Output) const;
};
class UAnimSequenceBase;

UCLASS()
class KOCHSIMULATOR_API UKochPlayerAnimInstance : public UKochEnemyAnimInstance
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "Koch|Player")
	bool bAiming = false;

	UPROPERTY(BlueprintReadOnly, Category = "Koch|Player")
	bool bSprinting = false;

	UPROPERTY(BlueprintReadOnly, Category = "Koch|Player")
	bool bWeaponDrawn = false;

	/** 1 = left hand pinned to the weapon's handguard (Two Bone IK in the graph); 0 while an upper-body montage
	 *  (reload, draw, melee) moves the hand itself. Blended, so the hand does not snap. */
	UPROPERTY(BlueprintReadOnly, Category = "Koch|Player")
	float LeftHandIKAlpha = 1.0f;

	/** Upper-body montage slot whose activity turns the left-hand IK off. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	FName UpperBodySlot = TEXT("UpperBody");

	/** Left-hand IK blend speed (1/s). */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player", meta = (ClampMin = 1))
	float LeftHandIKBlendSpeed = 12.0f;

	/** Jump take-off and landing, played on JumpSlot (the graph has no jump states; set by setup_hero_true_fp.py). */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	TObjectPtr<UAnimSequenceBase> JumpStartClip;

	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	TObjectPtr<UAnimSequenceBase> LandClip;

	/** "UpperBody" until the graph gets a full-body slot; then "FullBody" so the legs tuck too. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	FName JumpSlot = TEXT("UpperBody");

	/** Falls shorter than this (s) land without the landing clip (steps, kerbs). */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player", meta = (ClampMin = 0, Units = "s"))
	float MinFallForLand = 0.3f;

	/** Support hand on the handguard, in the gun's axes (X along the bore, Y to its right, Z up): where the fingers point
	 *  (wrist -> knuckles: across under the handguard to its right side) and where the palm faces (up into it). The palm
	 *  is made perpendicular to the fingers, so keep the two roughly perpendicular. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	FVector LeftFingerDirection = FVector(0.25, 0.96, 0.05);

	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	FVector LeftPalmDirection = FVector(0.0, -0.3, 0.95);

	/** Hands keep the clip's angle relative to its gun and are only moved onto this gun's grips. Off (default): the hand
	 *  frames below orient the hands (the clip's support-hand angle swings the forearm across the view on this gun).
	 *  Either way the fingers keep the clip's authored shape; the grip bake only nudges them out of / onto the gun. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	bool bClipHandAngles = false;

	/** Where the support hand's thumb points, in the gun's axes: forward along the handguard's left side. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	FVector LeftThumbDirection = FVector(0.9, -0.15, 0.25);

	/** Firing hand on the pistol grip, in the gun's axes: knuckles forward and up round the grip's front, palm toward
	 *  the gun's left (used when the weapon data gives FKochWeaponGrip::RightKnuckle). */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	FVector RightFingerDirection = FVector(0.8, -0.1, 0.55);

	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	FVector RightPalmDirection = FVector(0.1, -0.95, 0.0);

	/** Magazine change, left hand: keys of (reload progress 0..1, knuckle offset from the handguard grip in the gun's axes,
	 *  cm: X along the bore, Y right, Z up). Handguard -> magazine -> pull it down out of view -> new one up -> seat -> back. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	TArray<FVector4> ReloadHandPath = {
		FVector4(0.00f,   0.0f,   0.0f,   0.0f),
		FVector4(0.12f, -13.0f,   0.0f,  -9.0f),
		FVector4(0.22f, -13.0f,   0.0f, -11.0f),
		FVector4(0.38f, -20.0f,  -8.0f, -24.0f),
		FVector4(0.58f, -20.0f,  -8.0f, -24.0f),
		FVector4(0.74f, -13.0f,   0.0f, -12.0f),
		FVector4(0.82f,  -8.0f,  -7.0f,  -7.0f),
		FVector4(0.96f,   0.0f,   0.0f,   0.0f) };

	/** Share of the hand's twist (against the clip's hand-to-forearm twist) the forearm takes, so the wrist does not tear. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player", meta = (ClampMin = 0, ClampMax = 1))
	float ForearmTwistShare = 0.7f;

	/** Arm IK blend speed (1/s) when a gun comes onto or leaves the camera pivot. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player", meta = (ClampMin = 1))
	float ArmIKBlendSpeed = 8.0f;

protected:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;

private:
	void UpdateArmIK(float DeltaSeconds);

	TWeakObjectPtr<UKochStanceComponent> Stance;
	TWeakObjectPtr<UKochTrueFirstPersonComponent> TrueFirstPerson;
	float ArmIKAlpha = 0.0f;
	float LeftGripAlpha = 0.0f;
	int32 CopiedBakeVersion = -1;
	bool bWasInAir = false;
	float AirTime = 0.0f;
};
