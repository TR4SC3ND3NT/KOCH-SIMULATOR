// See KochPlayerAnimInstance.h.

#include "Player/KochPlayerAnimInstance.h"
#include "Player/KochStanceComponent.h"
#include "Player/KochTrueFirstPersonComponent.h"
#include "Variant_Shooter/ShooterCharacter.h"
#include "Animation/AnimSequenceBase.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "TwoBoneIK.h"

namespace
{
	const FName ArmIKUpperArmR(TEXT("upperarm_r"));
	const FName ArmIKLowerArmR(TEXT("lowerarm_r"));
	const FName ArmIKHandR(TEXT("hand_r"));
	const FName ArmIKUpperArmL(TEXT("upperarm_l"));
	const FName ArmIKLowerArmL(TEXT("lowerarm_l"));
	const FName ArmIKHandL(TEXT("hand_l"));
	const FName ArmIKKnuckleL(TEXT("middle_01_l"));
	const FName ArmIKIndexL(TEXT("index_01_l"));
	const FName ArmIKPinkyL(TEXT("pinky_01_l"));
	const FName ArmIKKnuckleR(TEXT("middle_01_r"));
	const FName ArmIKIndexR(TEXT("index_01_r"));
	const FName ArmIKPinkyR(TEXT("pinky_01_r"));

	/** Rotation that turns a hand (Hand: its bone's component transform; Knuckle/Index/Pinky: finger base bones) so its
	 *  fingers point along Fingers and its palm faces Palm. Measured on the skeleton: no bone-axis convention assumed.
	 *  bLeft: the palm normal is across x fingers for a left hand, fingers x across for a right one. */
	FQuat ArmIKHandRotation(FCSPose<FCompactPose>& Pose, const FTransform& Hand, FCompactPoseBoneIndex Knuckle, FCompactPoseBoneIndex Index,
		FCompactPoseBoneIndex Pinky, const FVector& Fingers, const FVector& Palm, bool bLeft, FVector& OutKnuckleInHand)
	{
		OutKnuckleInHand = Pose.GetComponentSpaceTransform(Knuckle).GetRelativeTransform(Hand).GetLocation();
		const FVector Across = Pose.GetComponentSpaceTransform(Index).GetRelativeTransform(Hand).GetLocation()
			- Pose.GetComponentSpaceTransform(Pinky).GetRelativeTransform(Hand).GetLocation();
		const FVector PalmInHand = bLeft ? FVector::CrossProduct(Across, OutKnuckleInHand) : FVector::CrossProduct(OutKnuckleInHand, Across);
		const FQuat HandFrame = FRotationMatrix::MakeFromXZ(OutKnuckleInHand, PalmInHand).ToQuat();
		return FRotationMatrix::MakeFromXZ(Fingers, Palm).ToQuat() * HandFrame.Inverse();
	}

	constexpr double ArmIKPoleDistance = 10.0;     // cm the right elbow hint is pushed down and out from the clip's elbow
	constexpr double ArmIKLeftPoleDistance = 40.0; // cm the left elbow hint sits below and outside the arm's midpoint
	constexpr double ArmIKStretchStart = 0.97;     // the arm may stretch from 97% of its length...
	constexpr double ArmIKStretchMax = 1.06;       // ...to 6% longer (unseen) before the hand stops short of the gun

	FCompactPoseBoneIndex ArmIKBone(const FBoneContainer& Bones, const FName Name)
	{
		const int32 MeshIndex = Bones.GetPoseBoneIndexForBoneName(Name);
		return MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	}

	/** Two-bone IK of one arm to Target (hand location and rotation), the elbow toward JointTarget. The forearm then
	 *  rolls by TwistShare of what keeps the hand-to-forearm twist as in the clip (the twist bones tear otherwise). */
	void SolveArm(FCSPose<FCompactPose>& Pose, FCompactPoseBoneIndex Upper, FCompactPoseBoneIndex Lower, FCompactPoseBoneIndex Hand,
		const FTransform& Target, const FVector& JointTarget, float TwistShare, TArray<FBoneTransform, TInlineAllocator<6>>& Out)
	{
		FTransform UpperT = Pose.GetComponentSpaceTransform(Upper);
		FTransform LowerT = Pose.GetComponentSpaceTransform(Lower);
		FTransform HandT = Pose.GetComponentSpaceTransform(Hand);
		const FQuat ClipHandInForearm = LowerT.GetRotation().Inverse() * HandT.GetRotation();
		AnimationCore::SolveTwoBoneIK(UpperT, LowerT, HandT, JointTarget, Target.GetLocation(), true, ArmIKStretchStart, ArmIKStretchMax);

		// roll about the forearm that would give back the clip's twist: Target = Roll * Forearm * ClipHandInForearm
		const FQuat Roll = Target.GetRotation() * (LowerT.GetRotation() * ClipHandInForearm).Inverse();
		FQuat Swing;
		FQuat Twist;
		Roll.ToSwingTwist((HandT.GetLocation() - LowerT.GetLocation()).GetSafeNormal(), Swing, Twist);
		LowerT.SetRotation((FQuat::Slerp(FQuat::Identity, Twist, TwistShare) * LowerT.GetRotation()).GetNormalized());
		HandT.SetRotation(Target.GetRotation());
		Out.Emplace(Upper, UpperT);
		Out.Emplace(Lower, LowerT);
		Out.Emplace(Hand, HandT);
	}
}

namespace
{
	constexpr float FingerThickness = 0.8f;      // cm added to a wrap cylinder's radius (half a finger)
	constexpr float FingerOpen = -35.0f;         // degrees the knuckle may open from the clip's curl before closing
	constexpr float FingerClose = 100.0f;        // degrees each joint may flex at most
	constexpr float FingerStep = 5.0f;           // degrees per search step before bisection

	/** Closes one finger on a cylinder the way a grip does: the knuckle flexes until the finger first touches, then the
	 *  middle joint until the rest touches, then the last joint. Points tested: joints, segment middles and the tip
	 *  (no tip bone: the last segment is taken as 0.85 of the middle one). A finger already inside is left as it is. */
	void WrapFinger(FCSPose<FCompactPose>& Pose, const FCompactPoseBoneIndex Joints[3], const FVector& Palm,
		const FVector& Centre, const FVector& Axis, float Radius, TArray<FBoneTransform, TInlineAllocator<32>>& Out)
	{
		FTransform T[3] = { Pose.GetComponentSpaceTransform(Joints[0]), Pose.GetComponentSpaceTransform(Joints[1]), Pose.GetComponentSpaceTransform(Joints[2]) };
		FVector P[4] = { T[0].GetLocation(), T[1].GetLocation(), T[2].GetLocation(), FVector::ZeroVector };
		P[3] = P[2] + (P[2] - P[1]) * 0.85;
		const FVector CurlAxis = FVector::CrossProduct((P[1] - P[0]).GetSafeNormal(), Palm).GetSafeNormal();
		if (CurlAxis.IsNearlyZero())
		{
			return;
		}
		const double Reach = Radius + FingerThickness;
		auto Inside = [&](const FVector& Q) { return FVector::CrossProduct(Q - Centre, Axis).SizeSquared() < Reach * Reach; };
		// does flexing joint K by Degrees put any point beyond it into the cylinder?
		auto Touches = [&](int32 K, float Degrees)
		{
			const FQuat Turn(CurlAxis, FMath::DegreesToRadians(Degrees));
			FVector Prev = P[K];
			for (int32 I = K + 1; I < 4; ++I)
			{
				const FVector Q = P[K] + Turn.RotateVector(P[I] - P[K]);
				if (Inside(Q) || Inside((Q + Prev) * 0.5))
				{
					return true;
				}
				Prev = Q;
			}
			return false;
		};

		bool bChanged = false;
		for (int32 K = 0; K < 3; ++K)
		{
			const float Start = K == 0 ? FingerOpen : 0.0f;
			if (Touches(K, Start))
			{
				continue; // already against (or in) the surface from here on
			}
			float Open = Start;
			float Closed = Start;
			bool bContact = false;
			for (float Degrees = Start + FingerStep; Degrees <= FingerClose; Degrees += FingerStep)
			{
				if (Touches(K, Degrees))
				{
					Closed = Degrees;
					bContact = true;
					break;
				}
				Open = Degrees;
			}
			if (!bContact)
			{
				if (K == 0)
				{
					return; // the finger does not reach the gun at all: the clip's pose stays
				}
				continue;
			}
			for (int32 Step = 0; Step < 6; ++Step)
			{
				const float Mid = (Open + Closed) * 0.5f;
				(Touches(K, Mid) ? Closed : Open) = Mid;
			}
			const FQuat Turn(CurlAxis, FMath::DegreesToRadians(Open));
			for (int32 I = K + 1; I < 4; ++I)
			{
				P[I] = P[K] + Turn.RotateVector(P[I] - P[K]);
			}
			for (int32 I = K; I < 3; ++I)
			{
				T[I].SetRotation((Turn * T[I].GetRotation()).GetNormalized());
				T[I].SetLocation(P[I]);
			}
			bChanged = true;
		}
		if (bChanged)
		{
			for (int32 I = 0; I < 3; ++I)
			{
				Out.Emplace(Joints[I], T[I]);
			}
		}
	}
}

namespace
{
	constexpr float TriggerRadius = 0.3f; // cm: the trigger blade as a thin bar across the gun
	constexpr bool bCylinderFingerWrap = false; // kept for guns without a readable model; authored fingers + bake win

	/** Swings a thumb (three joints) about its base so it points along Want (component space), segments unchanged. */
	void AimThumb(FCSPose<FCompactPose>& Pose, const FCompactPoseBoneIndex Joints[3], const FVector& Want, TArray<FBoneTransform, TInlineAllocator<32>>& Out)
	{
		FTransform T[3] = { Pose.GetComponentSpaceTransform(Joints[0]), Pose.GetComponentSpaceTransform(Joints[1]), Pose.GetComponentSpaceTransform(Joints[2]) };
		const FVector Base = T[0].GetLocation();
		const FVector Current = (T[2].GetLocation() - Base).GetSafeNormal();
		if (Current.IsNearlyZero() || Want.IsNearlyZero())
		{
			return;
		}
		const FQuat Swing = FQuat::FindBetweenNormals(Current, Want.GetSafeNormal());
		for (int32 I = 0; I < 3; ++I)
		{
			T[I].SetRotation((Swing * T[I].GetRotation()).GetNormalized());
			T[I].SetLocation(Base + Swing.RotateVector(T[I].GetLocation() - Base));
			Out.Emplace(Joints[I], T[I]);
		}
	}
}

bool FKochPlayerAnimInstanceProxy::Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* InRootNode)
{
	if (InRootNode != GetRootNode() || ArmIK.Alpha <= 0.0f)
	{
		return false;
	}
	EvaluateAnimationNode_WithRoot(Output, InRootNode);
	ApplyArmIK(Output);
	if (ArmIK.bAuthored)
	{
		ApplyAuthoredFingers(Output);
		return true;
	}
	// no procedural finger curl: the fingers keep the clip's authored shape and the grip bake starts from it
	if (bCylinderFingerWrap && ((ArmIK.LeftWrapRadius > 0.0f && ArmIK.LeftBake.IsEmpty()) || (ArmIK.RightWrapRadius > 0.0f && ArmIK.RightBake.IsEmpty())))
	{
		WrapFingers(Output);
	}
	if (!ArmIK.LeftBake.IsEmpty() || !ArmIK.RightBake.IsEmpty())
	{
		ApplyBakedFingers(Output);
	}
	return true;
}

void FKochPlayerAnimInstanceProxy::ApplyAuthoredFingers(FPoseContext& Output) const
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const FCompactPoseBoneIndex HandR = ArmIKBone(Bones, ArmIKHandR);
	const FCompactPoseBoneIndex HandL = ArmIKBone(Bones, ArmIKHandL);
	if (HandR == INDEX_NONE || HandL == INDEX_NONE)
	{
		return;
	}
	FCSPose<FCompactPose> Pose;
	Pose.InitPose(Output.Pose);
	const FTransform HandRCS = Pose.GetComponentSpaceTransform(HandR);
	const FTransform HandLCS = Pose.GetComponentSpaceTransform(HandL);
	TArray<FBoneTransform, TInlineAllocator<32>> Fingers;
	for (int32 I = 0; I < ArmIK.AuthoredFingerBones.Num() && I < ArmIK.AuthoredFingers.Num(); ++I)
	{
		const FName Name = ArmIK.AuthoredFingerBones[I];
		const FCompactPoseBoneIndex Bone = ArmIKBone(Bones, Name);
		if (Bone != INDEX_NONE)
		{
			const bool bLeft = Name.ToString().EndsWith(TEXT("_l"));
			Fingers.Emplace(Bone, ArmIK.AuthoredFingers[I] * (bLeft ? HandLCS : HandRCS));
		}
	}
	if (Fingers.IsEmpty())
	{
		return;
	}
	Fingers.Sort(FCompareBoneTransformIndex());
	Pose.LocalBlendCSBoneTransforms(Fingers, ArmIK.Alpha);
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(Pose), Output.Pose);
}

void FKochPlayerAnimInstanceProxy::ApplyBakedFingers(FPoseContext& Output) const
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	FCSPose<FCompactPose> Pose;
	Pose.InitPose(Output.Pose);
	TArray<FBoneTransform, TInlineAllocator<32>> Fitted;
	auto Replay = [&](const FName HandName, const TArray<FName>& Names, const TArray<FTransform>& Relative, float Alpha)
	{
		const FCompactPoseBoneIndex Hand = ArmIKBone(Bones, HandName);
		if (Hand == INDEX_NONE || Alpha <= 0.0f)
		{
			return;
		}
		const FTransform HandCS = Pose.GetComponentSpaceTransform(Hand);
		for (int32 I = 0; I < Names.Num() && I < Relative.Num(); ++I)
		{
			const FCompactPoseBoneIndex Bone = ArmIKBone(Bones, Names[I]);
			if (Bone != INDEX_NONE)
			{
				FTransform Blended;
				Blended.Blend(Pose.GetComponentSpaceTransform(Bone), Relative[I] * HandCS, Alpha);
				Fitted.Emplace(Bone, Blended);
			}
		}
	};
	Replay(ArmIKHandL, ArmIK.LeftBakeBones, ArmIK.LeftBake, ArmIK.LeftBakeAlpha);
	Replay(ArmIKHandR, ArmIK.RightBakeBones, ArmIK.RightBake, 1.0f);
	if (Fitted.IsEmpty())
	{
		return;
	}
	Fitted.Sort(FCompareBoneTransformIndex());
	Pose.LocalBlendCSBoneTransforms(Fitted, ArmIK.Alpha);
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(Pose), Output.Pose);
}

void FKochPlayerAnimInstanceProxy::WrapFingers(FPoseContext& Output) const
{
	// the thumb opposes the fingers (another curl axis): it keeps the clip's pose
	static const TCHAR* Fingers[] = { TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	FCSPose<FCompactPose> Pose;
	Pose.InitPose(Output.Pose);
	TArray<FBoneTransform, TInlineAllocator<32>> Curled;

	auto WrapHand = [&](const TCHAR* Side, bool bLeft, const FVector& Centre, const FVector& Axis, float Radius)
	{
		if (Radius <= 0.0f)
		{
			return;
		}
		auto Bone = [&](const TCHAR* Finger, int32 Joint) { return ArmIKBone(Bones, FName(*FString::Printf(TEXT("%s_0%d_%s"), Finger, Joint, Side))); };
		const FCompactPoseBoneIndex Hand = ArmIKBone(Bones, FName(*FString::Printf(TEXT("hand_%s"), Side)));
		const FCompactPoseBoneIndex Middle = Bone(TEXT("middle"), 1);
		const FCompactPoseBoneIndex Index = Bone(TEXT("index"), 1);
		const FCompactPoseBoneIndex Pinky = Bone(TEXT("pinky"), 1);
		if (Hand == INDEX_NONE || Middle == INDEX_NONE || Index == INDEX_NONE || Pinky == INDEX_NONE)
		{
			return;
		}
		const FVector Along = Pose.GetComponentSpaceTransform(Middle).GetLocation() - Pose.GetComponentSpaceTransform(Hand).GetLocation();
		const FVector Across = Pose.GetComponentSpaceTransform(Index).GetLocation() - Pose.GetComponentSpaceTransform(Pinky).GetLocation();
		const FVector Palm = (bLeft ? FVector::CrossProduct(Across, Along) : FVector::CrossProduct(Along, Across)).GetSafeNormal();
		for (const TCHAR* Finger : Fingers)
		{
			const FCompactPoseBoneIndex Joints[3] = { Bone(Finger, 1), Bone(Finger, 2), Bone(Finger, 3) };
			if (Joints[0] != INDEX_NONE && Joints[1] != INDEX_NONE && Joints[2] != INDEX_NONE)
			{
				// the firing hand's index finger rests on the trigger, the rest close on the grip
				const bool bTriggerFinger = !bLeft && ArmIK.bTrigger && FCString::Strcmp(Finger, TEXT("index")) == 0;
				WrapFinger(Pose, Joints, Palm, bTriggerFinger ? ArmIK.TriggerCentre : Centre, bTriggerFinger ? ArmIK.TriggerAxis : Axis,
					bTriggerFinger ? TriggerRadius : Radius, Curled);
			}
		}
		if (bLeft && !ArmIK.LeftThumb.IsZero())
		{
			const FCompactPoseBoneIndex Thumb[3] = { Bone(TEXT("thumb"), 1), Bone(TEXT("thumb"), 2), Bone(TEXT("thumb"), 3) };
			if (Thumb[0] != INDEX_NONE && Thumb[1] != INDEX_NONE && Thumb[2] != INDEX_NONE)
			{
				AimThumb(Pose, Thumb, ArmIK.LeftThumb, Curled);
			}
		}
	};
	WrapHand(TEXT("l"), true, ArmIK.LeftWrapCentre, ArmIK.LeftWrapAxis, ArmIK.LeftBake.IsEmpty() ? ArmIK.LeftWrapRadius * ArmIK.LeftGripAlpha : 0.0f);
	WrapHand(TEXT("r"), false, ArmIK.RightWrapCentre, ArmIK.RightWrapAxis, ArmIK.RightBake.IsEmpty() ? ArmIK.RightWrapRadius : 0.0f);
	if (Curled.IsEmpty())
	{
		return;
	}
	Curled.Sort(FCompareBoneTransformIndex());
	Pose.LocalBlendCSBoneTransforms(Curled, ArmIK.Alpha);
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(Pose), Output.Pose);
}

void FKochPlayerAnimInstanceProxy::ApplyArmIK(FPoseContext& Output) const
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const FCompactPoseBoneIndex UpperR = ArmIKBone(Bones, ArmIKUpperArmR);
	const FCompactPoseBoneIndex LowerR = ArmIKBone(Bones, ArmIKLowerArmR);
	const FCompactPoseBoneIndex HandR = ArmIKBone(Bones, ArmIKHandR);
	const FCompactPoseBoneIndex UpperL = ArmIKBone(Bones, ArmIKUpperArmL);
	const FCompactPoseBoneIndex LowerL = ArmIKBone(Bones, ArmIKLowerArmL);
	const FCompactPoseBoneIndex HandL = ArmIKBone(Bones, ArmIKHandL);
	if (UpperR == INDEX_NONE || LowerR == INDEX_NONE || HandR == INDEX_NONE || UpperL == INDEX_NONE || LowerL == INDEX_NONE || HandL == INDEX_NONE)
	{
		return; // LOD without arm bones
	}

	FCSPose<FCompactPose> Pose;
	Pose.InitPose(Output.Pose);

	// the clip's gun (where the clip holds it) and the left hand relative to it, before anything moves
	const FTransform ClipGun = ArmIK.GunRelHand * Pose.GetComponentSpaceTransform(HandR);
	const FTransform ClipLeft = Pose.GetComponentSpaceTransform(HandL);
	FTransform RightTarget = ArmIK.bAuthored ? ArmIK.AuthoredHandR : ArmIK.GunRelHand.Inverse() * ArmIK.GunCS;
	RightTarget.AddToTranslation(ArmIK.GunCS.TransformVectorNoScale(ArmIK.RightPalmOffset));
	const FCompactPoseBoneIndex KnuckleR = ArmIKBone(Bones, ArmIKKnuckleR);
	const FCompactPoseBoneIndex IndexR = ArmIKBone(Bones, ArmIKIndexR);
	const FCompactPoseBoneIndex PinkyR = ArmIKBone(Bones, ArmIKPinkyR);
	if (!ArmIK.bAuthored && ArmIK.bRightGrip && KnuckleR != INDEX_NONE && IndexR != INDEX_NONE && PinkyR != INDEX_NONE)
	{
		// firing hand wrapped round the pistol grip (the clip's hold belongs to another rifle)
		FVector KnuckleInHand;
		const FQuat Procedural = ArmIKHandRotation(Pose, Pose.GetComponentSpaceTransform(HandR), KnuckleR, IndexR, PinkyR,
			ArmIK.RightFingers, ArmIK.RightPalm, false, KnuckleInHand);
		// authored: the clip's hold on its gun (GunRelHand), only moved so the knuckle sits on this gun's grip
		const FQuat Grip = ArmIK.bClipHandAngles ? RightTarget.GetRotation() : Procedural;
		RightTarget.SetRotation(Grip);
		RightTarget.SetLocation(ArmIK.GunCS.TransformPosition(ArmIK.RightGrip) - Grip.RotateVector(KnuckleInHand));
	}
	FTransform LeftTarget = ClipLeft.GetRelativeTransform(ClipGun) * ArmIK.GunCS;

	// the support hand: the clip's grip rarely fits this gun, so the hand is posed on the handguard from its own bones
	// (finger and palm directions measured on the skeleton, so no bone-axis convention is assumed), knuckles on the grip
	const FCompactPoseBoneIndex KnuckleL = ArmIKBone(Bones, ArmIKKnuckleL);
	const FCompactPoseBoneIndex IndexL = ArmIKBone(Bones, ArmIKIndexL);
	const FCompactPoseBoneIndex PinkyL = ArmIKBone(Bones, ArmIKPinkyL);
	if (ArmIK.bAuthored)
	{
		LeftTarget = ArmIK.AuthoredHandL;
	}
	else if (ArmIK.LeftGripAlpha > 0.0f && KnuckleL != INDEX_NONE && IndexL != INDEX_NONE && PinkyL != INDEX_NONE)
	{
		FVector KnuckleInHand;
		const FQuat Procedural = ArmIKHandRotation(Pose, ClipLeft, KnuckleL, IndexL, PinkyL, ArmIK.LeftFingers, ArmIK.LeftPalm, true, KnuckleInHand);
		// authored: the clip's support hand angle relative to its gun, carried over to this gun
		const FQuat GripRotation = ArmIK.bClipHandAngles ? LeftTarget.GetRotation() : Procedural;
		const FVector Wrist = ArmIK.GunCS.TransformPosition(ArmIK.LeftGrip) - GripRotation.RotateVector(KnuckleInHand);
		const double GripAlpha = ArmIK.LeftGripAlpha;
		LeftTarget.SetLocation(FMath::Lerp(LeftTarget.GetLocation(), Wrist, GripAlpha));
		LeftTarget.SetRotation(FQuat::Slerp(LeftTarget.GetRotation(), GripRotation, GripAlpha).GetNormalized());
	}

	// elbows: the right one where the clip had it relative to the clip's gun (the clip holds this grip), the left one
	// down and out from between shoulder and hand (the clip's left arm belongs to another grip)
	const FVector RightElbow = ArmIK.bAuthored
		? (Pose.GetComponentSpaceTransform(UpperR).GetLocation() + RightTarget.GetLocation()) * 0.5 + ArmIK.RightPole * ArmIKLeftPoleDistance
		: ArmIK.GunCS.TransformPosition(ClipGun.InverseTransformPosition(Pose.GetComponentSpaceTransform(LowerR).GetLocation())) + ArmIK.RightPole * ArmIKPoleDistance;
	const FVector LeftElbow = (Pose.GetComponentSpaceTransform(UpperL).GetLocation() + LeftTarget.GetLocation()) * 0.5
		+ ArmIK.LeftPole * ArmIKLeftPoleDistance;

	TArray<FBoneTransform, TInlineAllocator<6>> Solved;
	SolveArm(Pose, UpperR, LowerR, HandR, RightTarget, RightElbow, ArmIK.ForearmTwistShare, Solved);
	SolveArm(Pose, UpperL, LowerL, HandL, LeftTarget, LeftElbow, ArmIK.ForearmTwistShare, Solved);
	Solved.Sort(FCompareBoneTransformIndex());

	Pose.LocalBlendCSBoneTransforms(Solved, ArmIK.Alpha);
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(Pose), Output.Pose);
}

FAnimInstanceProxy* UKochPlayerAnimInstance::CreateAnimInstanceProxy()
{
	return new FKochPlayerAnimInstanceProxy(this);
}

void UKochPlayerAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete static_cast<FKochPlayerAnimInstanceProxy*>(InProxy);
}

void UKochPlayerAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	if (const APawn* Pawn = TryGetPawnOwner())
	{
		Stance = Pawn->FindComponentByClass<UKochStanceComponent>();
		TrueFirstPerson = Pawn->FindComponentByClass<UKochTrueFirstPersonComponent>();
	}
}

void UKochPlayerAnimInstance::UpdateArmIK(float DeltaSeconds)
{
	FKochArmIK& ArmIK = GetProxyOnGameThread<FKochPlayerAnimInstanceProxy>().ArmIK;
	const UKochTrueFirstPersonComponent* TrueFp = TrueFirstPerson.Get();
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const APawn* Pawn = TryGetPawnOwner();
	FKochGunHold Hold;
	const bool bTargets = TrueFp && Mesh && Pawn && TrueFp->GetArmIKTargets(Hold);
	ArmIKAlpha = FMath::FInterpConstantTo(ArmIKAlpha, bTargets ? 1.0f : 0.0f, DeltaSeconds, ArmIKBlendSpeed);
	ArmIK.Alpha = ArmIKAlpha;
	// the support hand is posed on the gun unless an upper-body clip (draw, melee, throw) moves it; a magazine change is keyed
	const bool bMagazineChange = bTargets && Hold.ReloadProgress >= 0.0f && ReloadHandPath.Num() > 1;
	LeftGripAlpha = FMath::FInterpConstantTo(LeftGripAlpha, (bMagazineChange || !IsSlotActive(UpperBodySlot)) ? 1.0f : 0.0f, DeltaSeconds, LeftHandIKBlendSpeed);
	ArmIK.LeftGripAlpha = LeftGripAlpha;
	if (!bTargets)
	{
		return; // fading out keeps the last targets
	}
	const FTransform MeshTransform = Mesh->GetComponentTransform();
	ArmIK.GunCS = Hold.GunWorld.GetRelativeTransform(MeshTransform);
	ArmIK.GunRelHand = Hold.GunRelHand;
	ArmIK.LeftGrip = Hold.LeftGrip;

	// support-hand directions: the gun's axes (bore, right, up) in component space, weighted by the tuning vectors
	const FVector GunForward = ArmIK.GunCS.TransformVectorNoScale(Hold.Forward);
	const FVector GunUp = ArmIK.GunCS.TransformVectorNoScale(Hold.Up);
	const FVector GunRight = FVector::CrossProduct(GunUp, GunForward);
	auto GunAxes = [&](const FVector& V) { return (GunForward * V.X + GunRight * V.Y + GunUp * V.Z).GetSafeNormal(); };
	ArmIK.LeftFingers = GunAxes(LeftFingerDirection);
	ArmIK.LeftPalm = GunAxes(LeftPalmDirection);

	if (bMagazineChange)
	{
		// smoothstep between the two keys around the progress, offsets in the gun's axes
		const float Progress = Hold.ReloadProgress;
		int32 Key = 0;
		while (Key + 2 < ReloadHandPath.Num() && ReloadHandPath[Key + 1].X <= Progress)
		{
			++Key;
		}
		const FVector4& A = ReloadHandPath[Key];
		const FVector4& B = ReloadHandPath[Key + 1];
		const float T = FMath::SmoothStep(0.0f, 1.0f, static_cast<float>((Progress - A.X) / FMath::Max(B.X - A.X, static_cast<double>(UE_KINDA_SMALL_NUMBER))));
		const FVector Offset = FMath::Lerp(FVector(A.Y, A.Z, A.W), FVector(B.Y, B.Z, B.W), T);
		const FVector GunRightLocal = FVector::CrossProduct(Hold.Up, Hold.Forward);
		ArmIK.LeftGrip = Hold.LeftGrip + Hold.Forward * Offset.X + GunRightLocal * Offset.Y + Hold.Up * Offset.Z;
	}
	ArmIK.ForearmTwistShare = ForearmTwistShare;
	ArmIK.bClipHandAngles = bClipHandAngles;
	ArmIK.bRightGrip = Hold.bRightGrip;
	ArmIK.RightGrip = Hold.RightGrip;

	// fingers fitted to this gun: copied only when a new bake arrives; the palms move by the bake's offsets
	if (Hold.BakeVersion != CopiedBakeVersion)
	{
		CopiedBakeVersion = Hold.BakeVersion;
		ArmIK.LeftBakeBones = Hold.LeftBake ? Hold.LeftBake->Bones : TArray<FName>();
		ArmIK.LeftBake = Hold.LeftBake ? Hold.LeftBake->RelativeToHand : TArray<FTransform>();
		ArmIK.RightBakeBones = Hold.RightBake ? Hold.RightBake->Bones : TArray<FName>();
		ArmIK.RightBake = Hold.RightBake ? Hold.RightBake->RelativeToHand : TArray<FTransform>();
	}
	const FVector LeftPalmOffset = Hold.LeftBake ? Hold.LeftBake->PalmOffset : FVector::ZeroVector;
	const FVector RightPalmOffset = Hold.RightBake ? Hold.RightBake->PalmOffset : FVector::ZeroVector;
	ArmIK.LeftGrip += LeftPalmOffset;
	ArmIK.RightGrip += RightPalmOffset;
	ArmIK.RightPalmOffset = ArmIK.bRightGrip ? FVector::ZeroVector : RightPalmOffset;
	ArmIK.LeftBakeAlpha = bMagazineChange ? 0.0f : LeftGripAlpha;

	// authored first-person clips: hands and fingers straight from the reference arms
	ArmIK.bAuthored = Hold.bAuthored && Hold.AuthoredFingerBones && Hold.AuthoredFingers;
	if (ArmIK.bAuthored)
	{
		ArmIK.AuthoredHandR = Hold.AuthoredHandR.GetRelativeTransform(MeshTransform);
		ArmIK.AuthoredHandL = Hold.AuthoredHandL.GetRelativeTransform(MeshTransform);
		if (ArmIK.AuthoredFingerBones.Num() != Hold.AuthoredFingerBones->Num())
		{
			ArmIK.AuthoredFingerBones = *Hold.AuthoredFingerBones;
		}
		ArmIK.AuthoredFingers.SetNum(Hold.AuthoredFingers->Num(), EAllowShrinking::No);
		for (int32 I = 0; I < ArmIK.AuthoredFingers.Num(); ++I)
		{
			ArmIK.AuthoredFingers[I] = (*Hold.AuthoredFingers)[I];
		}
	}
	ArmIK.RightFingers = GunAxes(RightFingerDirection);
	ArmIK.RightPalm = GunAxes(RightPalmDirection);
	ArmIK.LeftWrapRadius = Hold.HandguardRadius;
	ArmIK.LeftWrapCentre = ArmIK.GunCS.TransformPosition(Hold.HandguardCentre);
	ArmIK.LeftWrapAxis = GunForward;
	ArmIK.RightWrapRadius = Hold.PistolGripRadius;
	ArmIK.RightWrapCentre = ArmIK.GunCS.TransformPosition(Hold.PistolGripCentre);
	ArmIK.RightWrapAxis = ArmIK.GunCS.TransformVectorNoScale(Hold.PistolGripAxis).GetSafeNormal();
	ArmIK.bTrigger = !Hold.TriggerPoint.IsZero();
	ArmIK.TriggerCentre = ArmIK.GunCS.TransformPosition(Hold.TriggerPoint);
	ArmIK.TriggerAxis = GunRight;
	ArmIK.LeftThumb = FVector::ZeroVector; // the authored thumb reads better than any swing

	// elbows down, out to the side and a little back, in the body's component space
	const FRotator Facing(0.0, Pawn->GetControlRotation().Yaw, 0.0);
	const FVector Down = MeshTransform.InverseTransformVectorNoScale(FVector::DownVector);
	const FVector Right = MeshTransform.InverseTransformVectorNoScale(Facing.RotateVector(FVector::RightVector));
	const FVector Back = MeshTransform.InverseTransformVectorNoScale(Facing.RotateVector(FVector::BackwardVector));
	ArmIK.RightPole = (Down + Right * 0.7 + Back * 0.2).GetSafeNormal();
	ArmIK.LeftPole = (Down - Right * 0.7 + Back * 0.2).GetSafeNormal();
}

void UKochPlayerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	if (const UKochStanceComponent* StanceComponent = Stance.Get())
	{
		bAiming = StanceComponent->IsAiming();
		bSprinting = StanceComponent->IsSprinting();
	}
	const AShooterCharacter* Shooter = Cast<AShooterCharacter>(TryGetPawnOwner());
	bWeaponDrawn = Shooter && Shooter->HasWeaponDrawn();

	// arm IK first: while it holds the gun, the graph's own left-hand IK is off, so the proxy reads the clip's grip
	UpdateArmIK(DeltaSeconds);
	const float Target = (bWeaponDrawn && !IsSlotActive(UpperBodySlot) && ArmIKAlpha <= 0.0f) ? 1.0f : 0.0f;
	LeftHandIKAlpha = FMath::FInterpConstantTo(LeftHandIKAlpha, Target, DeltaSeconds, LeftHandIKBlendSpeed);

	// jump and land as one-shot clips: the take-off when leaving the ground upwards, the landing after a real fall
	if (bIsInAir)
	{
		const APawn* Pawn = TryGetPawnOwner();
		if (!bWasInAir && JumpStartClip && Pawn && Pawn->GetVelocity().Z > 100.0)
		{
			PlaySlotAnimationAsDynamicMontage(JumpStartClip, JumpSlot, 0.1f, 0.25f);
		}
		AirTime += DeltaSeconds;
	}
	else
	{
		if (bWasInAir && LandClip && AirTime >= MinFallForLand)
		{
			PlaySlotAnimationAsDynamicMontage(LandClip, JumpSlot, 0.05f, 0.3f);
		}
		AirTime = 0.0f;
	}
	bWasInAir = bIsInAir;
}
