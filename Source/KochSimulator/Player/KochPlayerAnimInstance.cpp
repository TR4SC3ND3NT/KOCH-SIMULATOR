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
		AnimationCore::SolveTwoBoneIK(UpperT, LowerT, HandT, JointTarget, Target.GetLocation(), false, 1.0, 1.0);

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

bool FKochPlayerAnimInstanceProxy::Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* InRootNode)
{
	if (InRootNode != GetRootNode() || ArmIK.Alpha <= 0.0f)
	{
		return false;
	}
	EvaluateAnimationNode_WithRoot(Output, InRootNode);
	ApplyArmIK(Output);
	return true;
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
	FTransform RightTarget = ArmIK.GunRelHand.Inverse() * ArmIK.GunCS;
	const FCompactPoseBoneIndex KnuckleR = ArmIKBone(Bones, ArmIKKnuckleR);
	const FCompactPoseBoneIndex IndexR = ArmIKBone(Bones, ArmIKIndexR);
	const FCompactPoseBoneIndex PinkyR = ArmIKBone(Bones, ArmIKPinkyR);
	if (ArmIK.bRightGrip && KnuckleR != INDEX_NONE && IndexR != INDEX_NONE && PinkyR != INDEX_NONE)
	{
		// firing hand wrapped round the pistol grip (the clip's hold belongs to another rifle)
		FVector KnuckleInHand;
		const FQuat Grip = ArmIKHandRotation(Pose, Pose.GetComponentSpaceTransform(HandR), KnuckleR, IndexR, PinkyR,
			ArmIK.RightFingers, ArmIK.RightPalm, false, KnuckleInHand);
		RightTarget.SetRotation(Grip);
		RightTarget.SetLocation(ArmIK.GunCS.TransformPosition(ArmIK.RightGrip) - Grip.RotateVector(KnuckleInHand));
	}
	FTransform LeftTarget = ClipLeft.GetRelativeTransform(ClipGun) * ArmIK.GunCS;

	// the support hand: the clip's grip rarely fits this gun, so the hand is posed on the handguard from its own bones
	// (finger and palm directions measured on the skeleton, so no bone-axis convention is assumed), knuckles on the grip
	const FCompactPoseBoneIndex KnuckleL = ArmIKBone(Bones, ArmIKKnuckleL);
	const FCompactPoseBoneIndex IndexL = ArmIKBone(Bones, ArmIKIndexL);
	const FCompactPoseBoneIndex PinkyL = ArmIKBone(Bones, ArmIKPinkyL);
	if (ArmIK.LeftGripAlpha > 0.0f && KnuckleL != INDEX_NONE && IndexL != INDEX_NONE && PinkyL != INDEX_NONE)
	{
		FVector KnuckleInHand;
		const FQuat GripRotation = ArmIKHandRotation(Pose, ClipLeft, KnuckleL, IndexL, PinkyL, ArmIK.LeftFingers, ArmIK.LeftPalm, true, KnuckleInHand);
		const FVector Wrist = ArmIK.GunCS.TransformPosition(ArmIK.LeftGrip) - GripRotation.RotateVector(KnuckleInHand);
		const double GripAlpha = ArmIK.LeftGripAlpha;
		LeftTarget.SetLocation(FMath::Lerp(LeftTarget.GetLocation(), Wrist, GripAlpha));
		LeftTarget.SetRotation(FQuat::Slerp(LeftTarget.GetRotation(), GripRotation, GripAlpha).GetNormalized());
	}

	// elbows: the right one where the clip had it relative to the clip's gun (the clip holds this grip), the left one
	// down and out from between shoulder and hand (the clip's left arm belongs to another grip)
	const FVector RightElbow = ArmIK.GunCS.TransformPosition(ClipGun.InverseTransformPosition(Pose.GetComponentSpaceTransform(LowerR).GetLocation()))
		+ ArmIK.RightPole * ArmIKPoleDistance;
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
	ArmIK.bRightGrip = Hold.bRightGrip;
	ArmIK.RightGrip = Hold.RightGrip;
	ArmIK.RightFingers = GunAxes(RightFingerDirection);
	ArmIK.RightPalm = GunAxes(RightPalmDirection);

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
