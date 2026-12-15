// Anim instance of the procedural first-person arms (the rifle pack's forearms and gloves) for everything the pack has no
// clip for: the knife and pepper spray (AKochHandItem), the off-hand grenade throw and the rifle coming out of / going back
// into the guitar case. Each hand gets a goal on a scene component: a closed fist (the rifle idle's hand on the pistol grip,
// its trigger finger curled like the others) whose grip frame is placed on the object, or the rifle hold (the hand exactly
// where the pack's idle pose has it on the rifle). A hand can blend between two goals (case -> handguard) and from its
// rest (hanging out of view, or as in the base pose). Two-bone IK, the shoulder helping on long reaches.
// Set up and fed every frame by UKochTrueFirstPersonComponent. Owner: R3.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "BonePose.h"
#include "KochItemArmsAnimInstance.generated.h"

class UAnimSequenceBase;

/** How a hand holds its goal. */
enum class EKochHandHold : uint8
{
	/** The fist's grip frame (origin on the axis the fingers close around, X away from the palm, Z toward the index finger). */
	Fist,
	/** As on the rifle in the base pose; the goal frame is the rifle mesh (the pack's SKM_Weapon_Full component). */
	Rifle,
	/** Any gun held like the pack's rifle: the goal frame is that gun's bore (X to the muzzle, Z up) placed where this
	 *  hand's fist closes (pistol grip, handguard); the fist turns relative to the bore as on the pack's rifle and the
	 *  trigger finger stays as authored. */
	RifleGrip
};

/** One hand's goal: a frame relative to a scene component. */
struct FKochHandGoal
{
	TWeakObjectPtr<USceneComponent> Parent;
	FTransform InParent = FTransform::Identity;
	EKochHandHold Hold = EKochHandHold::Fist;

	FKochHandGoal() = default;
	FKochHandGoal(USceneComponent* InParentComponent, const FTransform& InFrame, EKochHandHold InHold)
		: Parent(InParentComponent), InParent(InFrame), Hold(InHold) {}
};

USTRUCT()
struct FKochItemArmsProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FKochItemArmsProxy() = default;
	explicit FKochItemArmsProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	/** One hand for one evaluation, in the arms' component space (written on the game thread). */
	struct FSide
	{
		FTransform GoalA = FTransform::Identity;
		FTransform GoalB = FTransform::Identity;
		EKochHandHold HoldA = EKochHandHold::Fist;
		EKochHandHold HoldB = EKochHandHold::Fist;
		bool bHasA = false;
		bool bHasB = false;
		float AToB = 0.0f;          // 0: goal A, 1: goal B
		float Alpha = 0.0f;         // 0: at rest, 1: on the goal
		bool bRestAsPose = false;   // rest as in the base pose instead of hanging at Rest
		FVector Rest = FVector::ZeroVector;
		FVector RestPole = FVector::ZeroVector;
		FVector GoalPole = FVector::ZeroVector;
		float Error = 0.0f;         // goal-to-hand distance after IK (cm), for the self-test
	};

	TObjectPtr<UAnimSequenceBase> BasePose = nullptr;
	FTransform RifleOnHand = FTransform::Identity;
	FTransform RifleBore = FTransform::Identity;
	FSide Sides[2];             // 0 right, 1 left

protected:
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	/** Each fist's grip frame in the base pose and the hand bone in it; measured once from the middle finger's joints. */
	void MeasureFist(FCSPose<FCompactPose>& Pose, int32 Side);

	/** Each hand relative to the rifle in the base pose (the rifle at RifleOnHand from the right hand). */
	void MeasureRifle(FCSPose<FCompactPose>& Pose);

	/** The hand transform a goal asks for (false: that hold was not measured). */
	bool HandFor(int32 Side, const FTransform& Goal, EKochHandHold Hold, FTransform& OutHand) const;

	/** A target beyond the arm's reach swings the clavicle so the shoulder follows, up to a limit; edits the local pose
	 *  (Pose, built from it, must be re-initialised after a true return). */
	static bool ReachWithShoulder(FCompactPose& LocalPose, FCSPose<FCompactPose>& Pose, int32 Side, const FVector& Target);

	/** The index finger takes Weight of the middle finger's curl (in the base pose it lies along the rifle's trigger guard). */
	static void CurlIndex(FCompactPose& Pose, int32 Side, float Weight);

	/** Hangs an arm at Rest (the hand keeping its turn on the forearm) or leaves it as posed, blended onto Target by Alpha. */
	void SolveSide(FCSPose<FCompactPose>& Pose, int32 Side, const FTransform* Target, TArray<FBoneTransform, TInlineAllocator<6>>& Out);

	FTransform HandInFist[2];
	FTransform HandInRifle[2];
	FQuat FistInBore[2] = { FQuat::Identity, FQuat::Identity };   // each fist's turn relative to the rifle's bore
	bool bFistValid[2] = { false, false };
	bool bRifleValid = false;
	bool bMeasured = false;
};

UCLASS(Transient, NotBlueprintable)
class KOCHSIMULATOR_API UKochItemArmsAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** A hand's goals: on A, or blended from A to B by AToB; the whole blended from rest by Alpha (0..1). Null A: at rest.
	 *  bRestAsPose: rest as in the base pose (the hand was on the rifle), else hanging out of view. Side 0 right, 1 left. */
	void SetHand(int32 Side, const FKochHandGoal* A, const FKochHandGoal* B = nullptr, float AToB = 0.0f, float Alpha = 1.0f, bool bRestAsPose = false);

	/** Authored pose the fists, the rifle hold and the resting arms come from (the rifle pack's idle pose). */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Arms")
	TObjectPtr<UAnimSequenceBase> BasePose;

	/** The rifle relative to the right hand in BasePose (the pack's demo attachment), and its bore frame (rear sight,
	 *  X to the muzzle, Z up) in the rifle mesh's space. */
	FTransform RifleOnHand = FTransform::Identity;
	FTransform RifleBore = FTransform::Identity;

	/** Where a free hand hangs, in the parent's (camera's) space (cm): low and to its side, out of view. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Arms")
	FVector LeftHandAway = FVector(0.0, -26.0, -70.0);

	UPROPERTY(EditDefaultsOnly, Category = "Koch|Arms")
	FVector RightHandAway = FVector(0.0, 26.0, -70.0);

	/** Distance between each IK'd hand and its goal in the last evaluated pose (cm; read by koch.PoseTest). */
	float GetHandError() const;
	float GetLeftHandError() const;

protected:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;

private:
	struct FHandState
	{
		FKochHandGoal A;
		FKochHandGoal B;
		bool bHasA = false;
		bool bHasB = false;
		float AToB = 0.0f;
		float Alpha = 0.0f;
		bool bRestAsPose = false;
	};
	FHandState Hands[2];
};
