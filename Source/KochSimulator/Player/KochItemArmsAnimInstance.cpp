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

	// elbow hints in camera space: a right fist's elbow down and out, a hanging arm's elbow back, a left fist's out and down
	const FVector ItemArmsRightPoleInCamera = FVector(0.0, 0.6, -1.0).GetSafeNormal();
	const FVector ItemArmsHangPoleInCamera[2] = { FVector(-1.0, 0.4, 0.0).GetSafeNormal(), FVector(-1.0, -0.4, 0.0).GetSafeNormal() };
	const FVector ItemArmsLeftPoleInCamera = FVector(-0.2, -1.0, -0.6).GetSafeNormal();

	FTransform BlendHands(const FTransform& A, const FTransform& B, float Alpha)
	{
		return FTransform(FQuat::Slerp(A.GetRotation(), B.GetRotation(), Alpha).GetNormalized(),
			FMath::Lerp(A.GetLocation(), B.GetLocation(), static_cast<double>(Alpha)));
	}

	/** How much of a hand's goal is a given hold (A and B blended; a missing goal counts as the other). */
	float HoldWeight(const FKochItemArmsProxy::FSide& Side, EKochHandHold Hold)
	{
		const float A = Side.bHasA ? (Side.HoldA == Hold ? 1.0f : 0.0f) : (Side.HoldB == Hold ? 1.0f : 0.0f);
		const float B = Side.bHasB ? (Side.HoldB == Hold ? 1.0f : 0.0f) : A;
		return FMath::Lerp(A, B, Side.bHasA && Side.bHasB ? Side.AToB : (Side.bHasB ? 1.0f : 0.0f));
	}
}

void UKochItemArmsAnimInstance::SetHand(int32 Side, const FKochHandGoal* A, const FKochHandGoal* B, float AToB, float Alpha, bool bRestAsPose)
{
	if (Side < 0 || Side > 1)
	{
		return;
	}
	FHandState& Hand = Hands[Side];
	Hand.bHasA = A != nullptr;
	Hand.bHasB = B != nullptr;
	Hand.A = A ? *A : FKochHandGoal();
	Hand.B = B ? *B : FKochHandGoal();
	Hand.AToB = FMath::Clamp(AToB, 0.0f, 1.0f);
	Hand.Alpha = FMath::Clamp(Alpha, 0.0f, 1.0f);
	Hand.bRestAsPose = bRestAsPose;
}

float UKochItemArmsAnimInstance::GetHandError() const
{
	return GetProxyOnGameThread<FKochItemArmsProxy>().Sides[0].Error;
}

float UKochItemArmsAnimInstance::GetLeftHandError() const
{
	return GetProxyOnGameThread<FKochItemArmsProxy>().Sides[1].Error;
}

void UKochItemArmsAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	FKochItemArmsProxy& Proxy = GetProxyOnGameThread<FKochItemArmsProxy>();
	Proxy.BasePose = BasePose;
	Proxy.RifleOnHand = RifleOnHand;
	Proxy.RifleBore = RifleBore;
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	if (!Mesh)
	{
		Proxy.Sides[0].Alpha = Proxy.Sides[1].Alpha = 0.0f;
		return;
	}
	// the goals and the arms all hang under the camera: only their relative placement matters; a parent's scale (a
	// scaled model) must not scale the hands
	const FTransform& ToComponent = Mesh->GetComponentTransform();
	auto InComponent = [&ToComponent](const FKochHandGoal& Goal, FTransform& Out)
	{
		const USceneComponent* Parent = Goal.Parent.Get();
		if (!Parent)
		{
			return false;
		}
		FTransform ParentWorld = Parent->GetComponentTransform();
		ParentWorld.RemoveScaling();
		Out = (Goal.InParent * ParentWorld).GetRelativeTransform(ToComponent);
		return true;
	};
	const FTransform InCamera = Mesh->GetRelativeTransform();
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FHandState& Hand = Hands[Side];
		FKochItemArmsProxy::FSide& Out = Proxy.Sides[Side];
		Out.bHasA = Hand.bHasA && InComponent(Hand.A, Out.GoalA);
		Out.bHasB = Hand.bHasB && InComponent(Hand.B, Out.GoalB);
		Out.HoldA = Hand.A.Hold;
		Out.HoldB = Hand.B.Hold;
		Out.AToB = Hand.AToB;
		Out.Alpha = Out.bHasA || Out.bHasB ? Hand.Alpha : 0.0f;
		Out.bRestAsPose = Hand.bRestAsPose;
		Out.Rest = InCamera.InverseTransformPosition(Side == 0 ? RightHandAway : LeftHandAway);
		Out.RestPole = InCamera.InverseTransformVectorNoScale(ItemArmsHangPoleInCamera[Side] * ItemArmsPoleDistance);
		Out.GoalPole = InCamera.InverseTransformVectorNoScale((Side == 0 ? ItemArmsRightPoleInCamera : ItemArmsLeftPoleInCamera) * ItemArmsPoleDistance);
	}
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

	// a fist curls the trigger finger like the others; on the rifle, or resting as in the base pose, it stays on the trigger
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FSide& S = Sides[Side];
		const float RestCurl = S.bRestAsPose ? 0.0f : 1.0f;
		const float GoalCurl = S.bHasA || S.bHasB ? HoldWeight(S, EKochHandHold::Fist) : RestCurl;
		CurlIndex(Output.Pose, Side, FMath::Lerp(RestCurl, GoalCurl, S.Alpha));
	}

	FCSPose<FCompactPose> Pose;
	Pose.InitPose(Output.Pose);
	if (!bMeasured)
	{
		bMeasured = true;
		MeasureFist(Pose, 0);
		MeasureFist(Pose, 1);
		MeasureRifle(Pose);   // after the fists: it uses them
	}

	FTransform Targets[2];
	bool bHasTarget[2] = { false, false };
	bool bReinit = false;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FSide& S = Sides[Side];
		FTransform A;
		FTransform B;
		const bool bA = S.bHasA && HandFor(Side, S.GoalA, S.HoldA, A);
		const bool bB = S.bHasB && HandFor(Side, S.GoalB, S.HoldB, B);
		bHasTarget[Side] = bA || bB;
		Targets[Side] = bA && bB ? BlendHands(A, B, S.AToB) : (bA ? A : B);
		if (bHasTarget[Side] && S.Alpha >= 1.0f)
		{
			bReinit |= ReachWithShoulder(Output.Pose, Pose, Side, Targets[Side].GetLocation());
		}
	}
	if (bReinit)
	{
		Pose.InitPose(Output.Pose);
	}

	TArray<FBoneTransform, TInlineAllocator<6>> Solved;
	SolveSide(Pose, 0, bHasTarget[0] ? &Targets[0] : nullptr, Solved);
	SolveSide(Pose, 1, bHasTarget[1] ? &Targets[1] : nullptr, Solved);
	if (Solved.IsEmpty())
	{
		return true;
	}
	Solved.Sort(FCompareBoneTransformIndex());
	Pose.LocalBlendCSBoneTransforms(Solved, 1.0f);
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(Pose), Output.Pose);
	return true;
}

bool FKochItemArmsProxy::HandFor(int32 Side, const FTransform& Goal, EKochHandHold Hold, FTransform& OutHand) const
{
	if (Hold == EKochHandHold::Rifle)
	{
		OutHand = HandInRifle[Side] * Goal;
		return bRifleValid;
	}
	if (Hold == EKochHandHold::RifleGrip)
	{
		OutHand = HandInFist[Side] * FTransform(FistInBore[Side]) * Goal;
		return bRifleValid && bFistValid[Side];
	}
	OutHand = HandInFist[Side] * Goal;
	return bFistValid[Side];
}

void FKochItemArmsProxy::SolveSide(FCSPose<FCompactPose>& Pose, int32 Side, const FTransform* Target, TArray<FBoneTransform, TInlineAllocator<6>>& Out)
{
	FSide& S = Sides[Side];
	S.Error = 0.0f;
	const FBoneContainer& Bones = Pose.GetPose().GetBoneContainer();
	const FCompactPoseBoneIndex Upper = KochArmIK::Bone(Bones, ItemArmsUpper[Side]);
	const FCompactPoseBoneIndex Lower = KochArmIK::Bone(Bones, ItemArmsLower[Side]);
	const FCompactPoseBoneIndex Hand = KochArmIK::Bone(Bones, ItemArmsHand[Side]);
	const float Alpha = Target ? FMath::Clamp(S.Alpha, 0.0f, 1.0f) : 0.0f;
	if (Upper == INDEX_NONE || Lower == INDEX_NONE || Hand == INDEX_NONE || (S.bRestAsPose && Alpha <= 0.0f))
	{
		return;
	}

	const FTransform UpperT = Pose.GetComponentSpaceTransform(Upper);
	const FTransform LowerT = Pose.GetComponentSpaceTransform(Lower);
	const FTransform HandT = Pose.GetComponentSpaceTransform(Hand);
	const FQuat HandInForearm = LowerT.GetRotation().Inverse() * HandT.GetRotation();
	const FVector BaseElbow = (LowerT.GetLocation() - (UpperT.GetLocation() + HandT.GetLocation()) * 0.5).GetSafeNormal() * ItemArmsPoleDistance;

	// at rest the hand is as in the base pose (its elbow too), or hangs at Rest keeping its turn on the forearm; on the
	// rifle the elbow is the base pose's, on a fist the side's own hint
	const FTransform RestTarget = S.bRestAsPose ? HandT : FTransform(HandT.GetRotation(), S.Rest);
	const FVector RestElbow = S.bRestAsPose ? BaseElbow : S.RestPole;
	const float OnGun = Target ? HoldWeight(S, EKochHandHold::Rifle) + HoldWeight(S, EKochHandHold::RifleGrip) : 0.0f;
	const FVector GoalElbow = FMath::Lerp(S.GoalPole, BaseElbow, static_cast<double>(FMath::Min(OnGun, 1.0f)));
	const FTransform Goal = Alpha > 0.0f ? BlendHands(RestTarget, *Target, Alpha) : RestTarget;
	const FVector Mid = (UpperT.GetLocation() + Goal.GetLocation()) * 0.5;
	const int32 First = Out.Num();
	KochArmIK::SolveArm(Pose, Upper, Lower, Hand, Goal, Mid + FMath::Lerp(RestElbow, GoalElbow, static_cast<double>(Alpha)), Alpha * ItemArmsTwistShare, Out);
	if (!S.bRestAsPose && Alpha < 1.0f)
	{
		const FQuat Kept = Out[First + 1].Transform.GetRotation() * HandInForearm;
		Out[First + 2].Transform.SetRotation(FQuat::Slerp(Kept, Goal.GetRotation(), Alpha).GetNormalized());
	}
	if (Alpha >= 1.0f)
	{
		S.Error = static_cast<float>(FVector::Dist(Out[First + 2].Transform.GetLocation(), Goal.GetLocation()));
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
	const FTransform ClavicleT = Pose.GetComponentSpaceTransform(Clavicle);
	const FVector Shoulder = Pose.GetComponentSpaceTransform(Upper).GetLocation();
	const FVector Elbow = Pose.GetComponentSpaceTransform(Lower).GetLocation();
	const double Length = FVector::Dist(Shoulder, Elbow) + FVector::Dist(Elbow, Pose.GetComponentSpaceTransform(Hand).GetLocation());
	const double Excess = FMath::Min(FVector::Dist(Shoulder, Target) - Length * ItemArmsReach, ItemArmsShoulderMax);
	if (Excess <= 0.0)
	{
		return false;
	}
	// swing the clavicle about its root so the shoulder moves Excess toward the target
	const FVector Moved = Shoulder + (Target - Shoulder).GetSafeNormal() * Excess;
	const FQuat Swing = FQuat::FindBetweenVectors(Shoulder - ClavicleT.GetLocation(), Moved - ClavicleT.GetLocation());
	const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Clavicle);
	const FQuat ParentRotation = Parent == INDEX_NONE ? FQuat::Identity : Pose.GetComponentSpaceTransform(Parent).GetRotation();
	LocalPose[Clavicle].SetRotation((ParentRotation.Inverse() * Swing * ClavicleT.GetRotation()).GetNormalized());
	return true;
}

void FKochItemArmsProxy::CurlIndex(FCompactPose& Pose, int32 Side, float Weight)
{
	if (Weight <= 0.0f)
	{
		return;
	}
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
		const FQuat Curled = (Pose.GetRefPose(Index).GetRotation() * MiddleBend).GetNormalized();
		Pose[Index].SetRotation(FQuat::Slerp(Pose[Index].GetRotation(), Curled, FMath::Min(Weight, 1.0f)).GetNormalized());
	}
}

void FKochItemArmsProxy::MeasureRifle(FCSPose<FCompactPose>& Pose)
{
	const FBoneContainer& Bones = Pose.GetPose().GetBoneContainer();
	const FCompactPoseBoneIndex HandR = KochArmIK::Bone(Bones, ItemArmsHand[0]);
	const FCompactPoseBoneIndex HandL = KochArmIK::Bone(Bones, ItemArmsHand[1]);
	if (HandR == INDEX_NONE || HandL == INDEX_NONE)
	{
		return;
	}
	const FTransform Rifle = RifleOnHand * Pose.GetComponentSpaceTransform(HandR);
	HandInRifle[0] = Pose.GetComponentSpaceTransform(HandR).GetRelativeTransform(Rifle);
	HandInRifle[1] = Pose.GetComponentSpaceTransform(HandL).GetRelativeTransform(Rifle);
	bRifleValid = true;
	// each fist's turn against the bore (Fist = HandInFist^-1 * Hand; Fist = FistInBore * Bore * Rifle), for other guns
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (bFistValid[Side])
		{
			const FTransform FistInRifle = HandInFist[Side].Inverse() * HandInRifle[Side];
			FistInBore[Side] = FistInRifle.GetRelativeTransform(RifleBore).GetRotation();
		}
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
