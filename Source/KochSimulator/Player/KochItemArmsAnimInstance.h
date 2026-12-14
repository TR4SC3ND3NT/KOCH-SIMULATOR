// Anim instance of the first-person arms (the rifle pack's forearms and gloves) while a one-handed item is held (knife,
// pepper spray: AKochHandItem). No clips exist for those, so the right hand keeps the closed fist of an authored pose (the
// rifle idle's hand on the pistol grip, its trigger finger curled like the others) and two-bone IK moves that fist onto
// the item's grip, following the item's own draw and use motion. The left hand hangs out of view, or throws a grenade
// (SetThrow; with a gun up only the left arm of this set is drawn). An empty right hand hangs out of view too.
// Set up and fed by UKochTrueFirstPersonComponent. Owner: R3.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "BonePose.h"
#include "KochItemArmsAnimInstance.generated.h"

class UAnimSequenceBase;

USTRUCT()
struct FKochItemArmsProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FKochItemArmsProxy() = default;
	explicit FKochItemArmsProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	// written on the game thread (NativeUpdateAnimation), read by Evaluate; all in the arms' component space
	TObjectPtr<UAnimSequenceBase> BasePose = nullptr;
	FTransform Grip = FTransform::Identity;
	FTransform ThrowGrip = FTransform::Identity;
	FVector RightPole = FVector::ZeroVector;    // elbow hint offsets from the arm's midpoint (cm)
	FVector LeftPole = FVector::ZeroVector;
	FVector ThrowPole = FVector::ZeroVector;
	FVector RightHand = FVector::ZeroVector;    // where an empty hand hangs
	FVector LeftHand = FVector::ZeroVector;
	float ThrowAlpha = 0.0f;                    // 0: the left hand rests (hangs, or as in the base pose), 1: on ThrowGrip
	bool bHasGrip = false;
	bool bThrowFromPose = false;                // the left hand rests as in the base pose (on the gun) instead of hanging

	/** Grip-to-hand errors of the last evaluation (cm), for the self-test. */
	float HandError = 0.0f;
	float LeftHandError = 0.0f;

protected:
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	/** Each fist's grip frame in the base pose (origin on the axis the fingers close around, X away from the palm, Z toward
	 *  the index finger) and the hand bone in it; measured once from the middle finger's three joints. 0 right, 1 left. */
	void MeasureFist(FCSPose<FCompactPose>& Pose, int32 Side);

	/** A target beyond the arm's reach (a stab's end) swings the clavicle so the shoulder follows, up to a limit; edits
	 *  the local pose (Pose, built from it, must be re-initialised after a true return). */
	static bool ReachWithShoulder(FCompactPose& LocalPose, FCSPose<FCompactPose>& Pose, int32 Side, const FVector& Target);

	/** The index finger takes the middle finger's curl (in the base pose it lies along the rifle's trigger guard). */
	static void CurlIndex(FCompactPose& Pose, int32 Side);

	/** Hangs an arm with its hand at Hand (the hand keeps its turn on the forearm), or blends it onto Grip by GripAlpha. */
	void SolveSide(FCSPose<FCompactPose>& Pose, int32 Side, const FTransform* GripTarget, float GripAlpha, bool bRestAsPose,
		const FVector& Rest, const FVector& RestPole, const FVector& GripPole, TArray<FBoneTransform, TInlineAllocator<6>>& Out, float& OutError) const;

	FTransform HandInFist[2];
	bool bFistValid[2] = { false, false };
	bool bFistMeasured = false;
};

UCLASS(Transient, NotBlueprintable)
class KOCHSIMULATOR_API UKochItemArmsAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** The item to hold: its grip frame relative to Parent (X away from the palm, Z along the handle toward the index
	 *  finger). Null Parent: the hand keeps the base pose. */
	void SetGrip(USceneComponent* Parent, const FTransform& InGripInParent);

	/** The left hand's throw: its grip frame relative to Parent (as SetGrip), blended in by Alpha (0..1) from its rest:
	 *  as in the base pose when bFromPose (it was on the gun), else hanging. Null Parent: no throw. */
	void SetThrow(USceneComponent* Parent, const FTransform& InGripInParent, float Alpha, bool bFromPose);

	/** Authored pose the fist and the resting arms come from. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Arms")
	TObjectPtr<UAnimSequenceBase> BasePose;

	/** Where a free hand hangs, in the parent's (camera's) space (cm): low and to its side, out of view. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Arms")
	FVector LeftHandAway = FVector(0.0, -26.0, -70.0);

	UPROPERTY(EditDefaultsOnly, Category = "Koch|Arms")
	FVector RightHandAway = FVector(0.0, 26.0, -70.0);

	/** Distance between each IK'd hand and its grip in the last evaluated pose (cm; read by koch.PoseTest). */
	float GetHandError() const;
	float GetLeftHandError() const;

protected:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;

private:
	TWeakObjectPtr<USceneComponent> GripParent;
	FTransform GripInParent = FTransform::Identity;
	TWeakObjectPtr<USceneComponent> ThrowParent;
	FTransform ThrowInParent = FTransform::Identity;
	float ThrowAlpha = 0.0f;
	bool bThrowFromPose = false;
};
