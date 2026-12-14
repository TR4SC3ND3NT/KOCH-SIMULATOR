// See KochItemArmsAnimInstance.h.

#include "Player/KochItemArmsAnimInstance.h"
#include "Player/KochArmIK.h"
#include "KochSimulator.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimationPoseData.h"
#include "Components/SkeletalMeshComponent.h"

namespace
{
	// [0] right, [1] left
	const FName ItemArmsClavicle[2] = { FName(TEXT("clavicle_r")), FName(TEXT("clavicle_l")) };
	const FName ItemArmsUpper[2] = { FName(TEXT("upperarm_r")), FName(TEXT("upperarm_l")) };
	const FName ItemArmsLower[2] = { FName(TEXT("lowerarm_r")), FName(TEXT("lowerarm_l")) };
	const FName ItemArmsHand[2] = { FName(TEXT("hand_r")), FName(TEXT("hand_l")) };
	const FName ItemArmsPinky[2] = { FName(TEXT("pinky_01_r")), FName(TEXT("pinky_01_l")) };
	const FName ItemArmsMiddle[2][3] = {
		{ FName(TEXT("middle_01_r")), FName(TEXT("middle_02_r")), FName(TEXT("middle_03_r")) },
		{ FName(TEXT("middle_01_l")), FName(TEXT("middle_02_l")), FName(TEXT("middle_03_l")) } };
	const FName ItemArmsIndex[2][3] = {
		{ FName(TEXT("index_01_r")), FName(TEXT("index_02_r")), FName(TEXT("index_03_r")) },
		{ FName(TEXT("index_01_l")), FName(TEXT("index_02_l")), FName(TEXT("index_03_l")) } };

	constexpr double ItemArmsPoleDistance = 30.0;   // cm from the arm's midpoint to the elbow hint
	constexpr float ItemArmsTwistShare = 0.5f;      // share of the hand's roll the forearm takes (as on the gun)
	constexpr double ItemArmsReach = 1.0;           // of the arm's length the IK may use before the shoulder helps (stretch ends at 1.06)
	constexpr double ItemArmsShoulderMax = 15.0;    // cm the shoulder may come forward (a full stab needs ~13)

	// elbow hints in camera space: the right elbow down and out, a hanging arm's elbow back, the throwing elbow out and down
	const FVector ItemArmsRightPoleInCamera = FVector(0.0, 0.6, -1.0).GetSafeNormal();
	const FVector ItemArmsLeftPoleInCamera = FVector(-1.0, -0.4, 0.0).GetSafeNormal();
	const FVector ItemArmsThrowPoleInCamera = FVector(-0.2, -1.0, -0.6).GetSafeNormal();
}

void UKochItemArmsAnimInstance::SetGrip(USceneComponent* Parent, const FTransform& InGripInParent)
{
	GripParent = Parent;
	GripInParent = InGripInParent;
}

void UKochItemArmsAnimInstance::SetThrow(USceneComponent* Parent, const FTransform& InGripInParent, float Alpha, bool bFromPose)
{
	ThrowParent = Parent;
	ThrowInParent = InGripInParent;
	ThrowAlpha = Parent ? FMath::Clamp(Alpha, 0.0f, 1.0f) : 0.0f;
	bThrowFromPose = bFromPose;
}

float UKochItemArmsAnimInstance::GetHandError() const
{
	return GetProxyOnGameThread<FKochItemArmsProxy>().HandError;
}

float UKochItemArmsAnimInstance::GetLeftHandError() const
{
	return GetProxyOnGameThread<FKochItemArmsProxy>().LeftHandError;
}

void UKochItemArmsAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	FKochItemArmsProxy& Proxy = GetProxyOnGameThread<FKochItemArmsProxy>();
	Proxy.BasePose = BasePose;
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const USceneComponent* Parent = GripParent.Get();
	const USceneComponent* Throw = ThrowParent.Get();
	Proxy.bHasGrip = Mesh && Parent;
	Proxy.ThrowAlpha = Mesh && Throw ? ThrowAlpha : 0.0f;
	Proxy.bThrowFromPose = bThrowFromPose;
	if (!Mesh)
	{
		return;
	}
	// the items and the arms all hang under the camera: only their relative placement matters
	const FTransform& ToComponent = Mesh->GetComponentTransform();
	// the parents' scale (a scaled grenade model) must not scale the hands
	if (Parent)
	{
		FTransform ParentWorld = Parent->GetComponentTransform();
		ParentWorld.RemoveScaling();
		Proxy.Grip = (GripInParent * ParentWorld).GetRelativeTransform(ToComponent);
	}
	if (Throw)
	{
		FTransform ThrowWorld = Throw->GetComponentTransform();
		ThrowWorld.RemoveScaling();
		Proxy.ThrowGrip = (ThrowInParent * ThrowWorld).GetRelativeTransform(ToComponent);
	}
	const FTransform InCamera = Mesh->GetRelativeTransform();
	Proxy.RightPole = InCamera.InverseTransformVectorNoScale(ItemArmsRightPoleInCamera * ItemArmsPoleDistance);
	Proxy.LeftPole = InCamera.InverseTransformVectorNoScale(ItemArmsLeftPoleInCamera * ItemArmsPoleDistance);
	Proxy.ThrowPole = InCamera.InverseTransformVectorNoScale(ItemArmsThrowPoleInCamera * ItemArmsPoleDistance);
	Proxy.RightHand = InCamera.InverseTransformPosition(RightHandAway);
	Proxy.LeftHand = InCamera.InverseTransformPosition(LeftHandAway);
}

FAnimInstanceProxy* UKochItemArmsAnimInstance::CreateAnimInstanceProxy()
{
	return new FKochItemArmsProxy(this);
}

void UKochItemArmsAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete static_cast<FKochItemArmsProxy*>(InProxy);
}

bool FKochItemArmsProxy::Evaluate(FPoseContext& Output)
{
	if (!BasePose)
	{
		Output.ResetToRefPose();
		return true;
	}
	FAnimationPoseData PoseData(Output);
	BasePose->GetAnimationPose(PoseData, FAnimExtractContext(0.0));
	CurlIndex(Output.Pose, 0);
	CurlIndex(Output.Pose, 1);

	FCSPose<FCompactPose> Pose;
	Pose.InitPose(Output.Pose);
	if (!bFistMeasured)
	{
		bFistMeasured = true;
		MeasureFist(Pose, 0);
		MeasureFist(Pose, 1);
	}

	const FTransform RightTarget = HandInFist[0] * Grip;
	const FTransform LeftTarget = HandInFist[1] * ThrowGrip;
	const bool bRightShoulder = bHasGrip && bFistValid[0] && ReachWithShoulder(Output.Pose, Pose, 0, RightTarget.GetLocation());
	const bool bLeftShoulder = ThrowAlpha >= 1.0f && bFistValid[1] && ReachWithShoulder(Output.Pose, Pose, 1, LeftTarget.GetLocation());
	if (bRightShoulder || bLeftShoulder)
	{
		Pose.InitPose(Output.Pose);
	}

	TArray<FBoneTransform, TInlineAllocator<6>> Solved;
	SolveSide(Pose, 0, bHasGrip && bFistValid[0] ? &RightTarget : nullptr, 1.0f, false, RightHand, RightPole, RightPole, Solved, HandError);
	SolveSide(Pose, 1, ThrowAlpha > 0.0f && bFistValid[1] ? &LeftTarget : nullptr, ThrowAlpha, bThrowFromPose, LeftHand, LeftPole, ThrowPole, Solved, LeftHandError);
	if (Solved.IsEmpty())
	{
		return true;
	}
	Solved.Sort(FCompareBoneTransformIndex());
	Pose.LocalBlendCSBoneTransforms(Solved, 1.0f);
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(Pose), Output.Pose);
	return true;
}

void FKochItemArmsProxy::SolveSide(FCSPose<FCompactPose>& Pose, int32 Side, const FTransform* GripTarget, float GripAlpha, bool bRestAsPose,
	const FVector& Rest, const FVector& RestPole, const FVector& GripPole, TArray<FBoneTransform, TInlineAllocator<6>>& Out, float& OutError) const
{
	OutError = 0.0f;
	const FBoneContainer& Bones = Pose.GetPose().GetBoneContainer();
	const FCompactPoseBoneIndex Upper = KochArmIK::Bone(Bones, ItemArmsUpper[Side]);
	const FCompactPoseBoneIndex Lower = KochArmIK::Bone(Bones, ItemArmsLower[Side]);
	const FCompactPoseBoneIndex Hand = KochArmIK::Bone(Bones, ItemArmsHand[Side]);
	const float Alpha = GripTarget ? FMath::Clamp(GripAlpha, 0.0f, 1.0f) : 0.0f;
	if (Upper == INDEX_NONE || Lower == INDEX_NONE || Hand == INDEX_NONE || (bRestAsPose && Alpha <= 0.0f))
	{
		return;
	}

	const FTransform UpperT = Pose.GetComponentSpaceTransform(Upper);
	const FTransform LowerT = Pose.GetComponentSpaceTransform(Lower);
	const FTransform HandT = Pose.GetComponentSpaceTransform(Hand);
	const FQuat HandInForearm = LowerT.GetRotation().Inverse() * HandT.GetRotation();

	// at rest the hand is as in the base pose (its elbow too), or hangs at Rest keeping its turn on the forearm
	const FTransform RestTarget = bRestAsPose ? HandT : FTransform(HandT.GetRotation(), Rest);
	const FVector RestElbow = bRestAsPose
		? (LowerT.GetLocation() - (UpperT.GetLocation() + HandT.GetLocation()) * 0.5).GetSafeNormal() * ItemArmsPoleDistance
		: RestPole;
	FTransform Target = RestTarget;
	if (Alpha > 0.0f)
	{
		Target.SetLocation(FMath::Lerp(RestTarget.GetLocation(), GripTarget->GetLocation(), static_cast<double>(Alpha)));
		Target.SetRotation(FQuat::Slerp(RestTarget.GetRotation(), GripTarget->GetRotation(), Alpha).GetNormalized());
	}
	const FVector Mid = (UpperT.GetLocation() + Target.GetLocation()) * 0.5;
	const int32 First = Out.Num();
	KochArmIK::SolveArm(Pose, Upper, Lower, Hand, Target, Mid + FMath::Lerp(RestElbow, GripPole, static_cast<double>(Alpha)), Alpha * ItemArmsTwistShare, Out);
	if (!bRestAsPose && Alpha < 1.0f)
	{
		const FQuat Kept = Out[First + 1].Transform.GetRotation() * HandInForearm;
		Out[First + 2].Transform.SetRotation(FQuat::Slerp(Kept, Target.GetRotation(), Alpha).GetNormalized());
	}
	if (Alpha >= 1.0f)
	{
		OutError = static_cast<float>(FVector::Dist(Out[First + 2].Transform.GetLocation(), GripTarget->GetLocation()));
	}
}

bool FKochItemArmsProxy::ReachWithShoulder(FCompactPose& LocalPose, FCSPose<FCompactPose>& Pose, int32 Side, const FVector& Target)
{
	const FBoneContainer& Bones = LocalPose.GetBoneContainer();
	const FCompactPoseBoneIndex Clavicle = KochArmIK::Bone(Bones, ItemArmsClavicle[Side]);
	const FCompactPoseBoneIndex Upper = KochArmIK::Bone(Bones, ItemArmsUpper[Side]);
	const FCompactPoseBoneIndex Lower = KochArmIK::Bone(Bones, ItemArmsLower[Side]);
	const FCompactPoseBoneIndex Hand = KochArmIK::Bone(Bones, ItemArmsHand[Side]);
	if (Clavicle == INDEX_NONE || Upper == INDEX_NONE || Lower == INDEX_NONE || Hand == INDEX_NONE)
	{
		return false;
	}
	FCSPose<FCompactPose>& Measure = Pose;
	const FTransform ClavicleT = Measure.GetComponentSpaceTransform(Clavicle);
	const FVector Shoulder = Measure.GetComponentSpaceTransform(Upper).GetLocation();
	const FVector Elbow = Measure.GetComponentSpaceTransform(Lower).GetLocation();
	const double Length = FVector::Dist(Shoulder, Elbow) + FVector::Dist(Elbow, Measure.GetComponentSpaceTransform(Hand).GetLocation());
	const double Excess = FMath::Min(FVector::Dist(Shoulder, Target) - Length * ItemArmsReach, ItemArmsShoulderMax);
	if (Excess <= 0.0)
	{
		return false;
	}
	// swing the clavicle about its root so the shoulder moves Excess toward the target
	const FVector Moved = Shoulder + (Target - Shoulder).GetSafeNormal() * Excess;
	const FQuat Swing = FQuat::FindBetweenVectors(Shoulder - ClavicleT.GetLocation(), Moved - ClavicleT.GetLocation());
	const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Clavicle);
	const FQuat ParentRotation = Parent == INDEX_NONE ? FQuat::Identity : Measure.GetComponentSpaceTransform(Parent).GetRotation();
	LocalPose[Clavicle].SetRotation((ParentRotation.Inverse() * Swing * ClavicleT.GetRotation()).GetNormalized());
	return true;
}

void FKochItemArmsProxy::CurlIndex(FCompactPose& Pose, int32 Side)
{
	const FBoneContainer& Bones = Pose.GetBoneContainer();
	for (int32 Joint = 0; Joint < 3; ++Joint)
	{
		const FCompactPoseBoneIndex Index = KochArmIK::Bone(Bones, ItemArmsIndex[Side][Joint]);
		const FCompactPoseBoneIndex Middle = KochArmIK::Bone(Bones, ItemArmsMiddle[Side][Joint]);
		if (Index == INDEX_NONE || Middle == INDEX_NONE)
		{
			continue;
		}
		// the middle finger's bend from the reference pose, on the index finger's own reference
		const FQuat MiddleBend = Pose.GetRefPose(Middle).GetRotation().Inverse() * Pose[Middle].GetRotation();
		Pose[Index].SetRotation((Pose.GetRefPose(Index).GetRotation() * MiddleBend).GetNormalized());
	}
}

void FKochItemArmsProxy::MeasureFist(FCSPose<FCompactPose>& Pose, int32 Side)
{
	const FBoneContainer& Bones = Pose.GetPose().GetBoneContainer();
	const FCompactPoseBoneIndex Hand = KochArmIK::Bone(Bones, ItemArmsHand[Side]);
	const FCompactPoseBoneIndex Index = KochArmIK::Bone(Bones, ItemArmsIndex[Side][0]);
	const FCompactPoseBoneIndex Pinky = KochArmIK::Bone(Bones, ItemArmsPinky[Side]);
	FVector Joint[3];
	for (int32 I = 0; I < 3; ++I)
	{
		const FCompactPoseBoneIndex Bone = KochArmIK::Bone(Bones, ItemArmsMiddle[Side][I]);
		if (Bone == INDEX_NONE || Hand == INDEX_NONE || Index == INDEX_NONE || Pinky == INDEX_NONE)
		{
			UE_LOG(LogKochSimulator, Warning, TEXT("Item arms: no finger bones on the arms skeleton, hand %d stays in the base pose"), Side);
			return;
		}
		Joint[I] = Pose.GetComponentSpaceTransform(Bone).GetLocation();
	}

	// circumcentre of the middle finger's three joints: the axis the curled finger closes around
	const FVector A = Joint[1] - Joint[0];
	const FVector B = Joint[2] - Joint[0];
	const FVector Normal = FVector::CrossProduct(A, B);
	const double Normal2 = Normal.SizeSquared();
	if (Normal2 < 1.0e-4)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Item arms: the base pose's middle finger %d is straight, the hand stays in the base pose"), Side);
		return;
	}
	const FVector Centre = Joint[0] + (FVector::CrossProduct(Normal, A) * B.SizeSquared() + FVector::CrossProduct(B, Normal) * A.SizeSquared()) / (2.0 * Normal2);
	FVector Axis = Normal / FMath::Sqrt(Normal2);
	if (FVector::DotProduct(Axis, Pose.GetComponentSpaceTransform(Index).GetLocation() - Pose.GetComponentSpaceTransform(Pinky).GetLocation()) < 0.0)
	{
		Axis = -Axis;
	}
	const FTransform HandT = Pose.GetComponentSpaceTransform(Hand);
	FVector Away = Centre - HandT.GetLocation();
	Away -= Axis * FVector::DotProduct(Away, Axis);
	if (!Away.Normalize())
	{
		return;
	}
	const FTransform Fist(FRotationMatrix::MakeFromXZ(Away, Axis).ToQuat(), Centre);
	HandInFist[Side] = HandT.GetRelativeTransform(Fist);
	bFistValid[Side] = true;
	UE_LOG(LogKochSimulator, Log, TEXT("Item arms: fist %d radius %.1f cm, wrist %s cm in the fist frame"),
		Side, (Joint[0] - Centre).Size(), *HandInFist[Side].GetLocation().ToCompactString());
}
