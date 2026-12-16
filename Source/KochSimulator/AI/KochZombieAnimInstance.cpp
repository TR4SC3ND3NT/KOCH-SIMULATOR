// See KochZombieAnimInstance.h.

#include "AI/KochZombieAnimInstance.h"
#include "Animation/AnimSequenceBase.h"
#include "AnimationRuntime.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"

namespace
{
	constexpr float ZombieMinStrideRate = 0.6f;   // slower than this the walk clip looks like slow motion: shorter steps instead
	constexpr float ZombieFlinchDecay = 7.0f;     // 1/s
	constexpr float ZombieMaxFlinch = 38.0f;      // degrees
}

////////////////////////////////////////////////////////////////////
// Pose (worker thread)

void FKochZombieAnimProxy::Sample(const UAnimSequenceBase& Sequence, float Time, FPoseContext& Out) const
{
	Out.ResetToRefPose();
	FAnimationPoseData Data(Out);
	Sequence.GetAnimationPose(Data, FAnimExtractContext(static_cast<double>(Time), false));
}

void FKochZombieAnimProxy::Mix(FPoseContext& Base, FPoseContext& Other, float OtherWeight)
{
	if (OtherWeight <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	FPoseContext Copy(Base);
	Copy = Base;
	const FAnimationPoseData From(Copy);
	const FAnimationPoseData To(Other);
	FAnimationPoseData Result(Base);
	FAnimationRuntime::BlendTwoPosesTogether(From, To, 1.0f - FMath::Min(OtherWeight, 1.0f), Result);
}

bool FKochZombieAnimProxy::Evaluate(FPoseContext& Output)
{
	if (!Idle || !Walk || !Jog)
	{
		return false;
	}
	Sample(*Idle, IdleTime, Output);
	if (Moving > 0.0f)
	{
		// one leg lags: the cycle runs unevenly through its two halves
		const float Uneven = FMath::Frac(Stride + Posture.Limp * FMath::Sin(Stride * UE_TWO_PI) / UE_PI);
		FPoseContext Step(Output);
		Sample(*Walk, Uneven * Walk->GetPlayLength(), Step);
		if (Running > 0.0f)
		{
			FPoseContext Run(Output);
			Sample(*Jog, Uneven * Jog->GetPlayLength(), Run);
			Mix(Step, Run, Running);
		}
		Mix(Output, Step, Moving);
	}
	if (Clip && ClipWeight > 0.0f)
	{
		FPoseContext Shot(Output);
		Sample(*Clip, ClipTime, Shot);
		Mix(Output, Shot, ClipWeight);
	}
	// the capsule moves him, never the clip
	const FCompactPoseBoneIndex Root(0);
	Output.Pose[Root] = Output.Pose.GetRefPose(Root);
	ApplyPosture(Output.Pose);
	return true;
}

void FKochZombieAnimProxy::ApplyPosture(FCompactPose& Pose) const
{
	const FBoneContainer& Bones = Pose.GetBoneContainer();
	FCSPose<FCompactPose> Component;
	Component.InitPose(Pose);
	struct FTurn
	{
		FCompactPoseBoneIndex Bone;
		FQuat Local;
	};
	TArray<FTurn, TInlineAllocator<16>> Turns;
	// Mesh space: he faces +Y, +X is his left. Turning about -X bends what stands up forward and lifts what hangs back.
	auto Turn = [&](const TCHAR* Name, float Forward, float ToRight, float Twist)
	{
		const int32 MeshIndex = Bones.GetPoseBoneIndexForBoneName(FName(Name));
		const FCompactPoseBoneIndex Bone = MeshIndex != INDEX_NONE ? Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex)) : FCompactPoseBoneIndex(INDEX_NONE);
		if (Bone.GetInt() == INDEX_NONE || Bone.IsRootBone())
		{
			return;
		}
		const FQuat InMesh = FQuat(FVector::YAxisVector, FMath::DegreesToRadians(-ToRight)) * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(-Forward))
			* FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Twist));
		const FQuat Parent = Component.GetComponentSpaceTransform(Pose.GetParentBoneIndex(Bone)).GetRotation();
		Turns.Add({ Bone, Parent.Inverse() * InMesh * Parent });
	};

	const float Step = FMath::Sin(Stride * UE_TWO_PI) * Moving;
	const float Breath = FMath::Sin(Clock * 1.7f);
	const float Twitch = FMath::Sin(Clock * 13.0f) * FMath::Max(0.0f, FMath::Sin(Clock * 0.9f) - 0.82f) * 45.0f;   // now and then
	const float Shake = Scream * FMath::Sin(Clock * 48.0f) * 2.2f;
	const float Body = (1.0f - 0.65f * ClipWeight) * (1.0f - Scream);      // a clip keeps its own lines, a scream overrides the hunch
	const float Hang = FMath::Lerp(Posture.HeadHang, -0.95f * Posture.Hunch, Stare);
	const float Bend = Posture.Hunch * Body + Breath * 1.5f - Flinch.X - 16.0f * Scream + ClawBend;
	const float Side = Posture.Sway * Step * Body + Flinch.Y + Shake;
	for (const TCHAR* Name : { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04") })
	{
		Turn(Name, Bend * 0.25f, Side * 0.25f, Step * 2.0f + ClawTwist * 0.25f);
	}
	Turn(TEXT("neck_01"), Hang * 0.5f * Body - 14.0f * Scream - Flinch.X * 0.3f - ClawBend * 0.4f, Posture.HeadTilt * 0.4f + Shake, 0.0f);
	Turn(TEXT("head"), Hang * 0.5f * Body - 18.0f * Scream - ClawBend * 0.4f, Posture.HeadTilt * 0.6f + Twitch + Shake, Twitch * 0.6f);
	const float Free = ReachWeight * (1.0f - ClipWeight) * (1.0f - ClawWeight);
	const float Lift = Posture.Reach * Free * (1.0f - Scream);
	const float Out = 34.0f * Scream;
	// hanging arms swing up against the bend of what stands: the opposite sign
	Turn(TEXT("upperarm_l"), -(Lift + Posture.ReachSplit * Free + Breath * 2.5f + Out * 0.4f + ClawLeft), -Out, 0.0f);
	Turn(TEXT("upperarm_r"), -(Lift - Posture.ReachSplit * 0.5f * Free - Breath * 2.5f + Out * 0.4f + ClawRight), Out, 0.0f);
	Turn(TEXT("lowerarm_l"), -(Lift * 0.35f + (ClawLeft > 0.0f ? ClawElbow : 0.0f)), 0.0f, 0.0f);
	Turn(TEXT("lowerarm_r"), -(Lift * 0.45f + (ClawRight > 0.0f ? ClawElbow : 0.0f)), 0.0f, 0.0f);
	for (const FTurn& One : Turns)
	{
		FTransform& Bone = Pose[One.Bone];
		Bone.SetRotation((One.Local * Bone.GetRotation()).GetNormalized());
	}
}

////////////////////////////////////////////////////////////////////
// State (game thread)

FAnimInstanceProxy* UKochZombieAnimInstance::CreateAnimInstanceProxy()
{
	return new FKochZombieAnimProxy(this);
}

void UKochZombieAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete static_cast<FKochZombieAnimProxy*>(InProxy);
}

void UKochZombieAnimInstance::SetGait(UAnimSequenceBase* InIdle, UAnimSequenceBase* InWalk, UAnimSequenceBase* InJog, float InWalkSpeed, float InJogSpeed)
{
	Idle = InIdle;
	Walk = InWalk;
	Jog = InJog;
	WalkSpeed = FMath::Max(InWalkSpeed, 1.0f);
	JogSpeed = FMath::Max(InJogSpeed, WalkSpeed + 1.0f);
}

void UKochZombieAnimInstance::PlayClip(UAnimSequenceBase* Clip, float Rate, float FadeIn, float FadeOut, float Hold)
{
	if (!Clip)
	{
		return;
	}
	ActiveClip = Clip;
	ClipRate = Rate;
	ClipTime = 0.0f;
	ClipFadeIn = FMath::Max(FadeIn, 0.01f);
	ClipFadeOut = FMath::Max(FadeOut, 0.01f);
	ClipEnd = FMath::Max(0.0f, (Hold > 0.0f ? FMath::Min(Hold * Rate, Clip->GetPlayLength()) : Clip->GetPlayLength()) - ClipFadeOut * Rate);
}

void UKochZombieAnimInstance::StopClip(float FadeOut)
{
	ClipFadeOut = FMath::Max(FadeOut, 0.01f);
	ClipEnd = FMath::Min(ClipEnd, ClipTime);
}

void UKochZombieAnimInstance::AddFlinch(const FVector& Push, float Degrees)
{
	const AActor* Owner = GetOwningActor();
	if (!Owner)
	{
		return;
	}
	const FVector Local = Owner->GetActorTransform().InverseTransformVectorNoScale(Push.GetSafeNormal2D());
	Flinch += FVector2f(static_cast<float>(-Local.X), static_cast<float>(Local.Y)) * Degrees;
	Flinch = Flinch.GetClampedToMaxSize(ZombieMaxFlinch);
}

void UKochZombieAnimInstance::StartScream(float Seconds)
{
	ScreamLeft = Seconds;
}

void UKochZombieAnimInstance::StartClaw(bool bLeft, bool bRight, float Seconds, float HitAt, float Power)
{
	bClawLeft = bLeft;
	bClawRight = bRight;
	ClawLength = FMath::Max(Seconds, 0.1f);
	ClawHit = FMath::Clamp(HitAt, 0.1f, 0.9f);
	ClawPower = Power;
	ClawTime = 0.0f;
}

void UKochZombieAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	const APawn* Pawn = TryGetPawnOwner();
	if (!Pawn || !Idle || !Walk || !Jog)
	{
		return;
	}
	if (!bStarted)
	{
		bStarted = true; // a crowd must not breathe and step as one
		Clock = FMath::FRandRange(0.0f, 60.0f);
		Stride = FMath::FRand();
		IdleTime = FMath::FRand() * Idle->GetPlayLength();
	}
	Clock += DeltaSeconds;
	const float Scale = FMath::Max(0.1f, static_cast<float>(Pawn->GetActorScale3D().Z)); // a giant takes giant steps
	SmoothSpeed = FMath::FInterpTo(SmoothSpeed, static_cast<float>(Pawn->GetVelocity().Size2D()) / Scale, DeltaSeconds, 9.0f);
	const float Running = FMath::Clamp((SmoothSpeed - WalkSpeed) / (JogSpeed - WalkSpeed), 0.0f, 1.0f);
	const float MadeFor = FMath::Lerp(WalkSpeed, JogSpeed, Running);
	const float Rate = FMath::Max(SmoothSpeed / MadeFor, ZombieMinStrideRate);
	const float Moving = FMath::Clamp(SmoothSpeed / (MadeFor * Rate), 0.0f, 1.0f);
	const float Cycle = FMath::Lerp(Walk->GetPlayLength(), Jog->GetPlayLength(), Running);
	if (SmoothSpeed > 4.0f)
	{
		Stride = FMath::Frac(Stride + DeltaSeconds * Rate / FMath::Max(Cycle, 0.1f));
	}
	IdleTime = FMath::Fmod(IdleTime + DeltaSeconds * 0.8f, FMath::Max(Idle->GetPlayLength(), 0.1f));

	if (ActiveClip)
	{
		ClipTime = FMath::Min(ClipTime + DeltaSeconds * ClipRate, ActiveClip->GetPlayLength());
		const bool bOver = ClipTime >= ClipEnd;
		ClipWeight = FMath::Clamp(ClipWeight + (bOver ? -DeltaSeconds / ClipFadeOut : DeltaSeconds / ClipFadeIn), 0.0f, 1.0f);
		if (bOver && ClipWeight <= 0.0f)
		{
			ActiveClip = nullptr;
		}
	}
	ReachWeight = FMath::FInterpTo(ReachWeight, bReaching ? 1.0f : 0.0f, DeltaSeconds, 3.0f);
	ScreamLeft = FMath::Max(0.0f, ScreamLeft - DeltaSeconds);
	Scream = FMath::FInterpTo(Scream, ScreamLeft > 0.0f ? 1.0f : 0.0f, DeltaSeconds, 9.0f);
	Stare = FMath::FInterpTo(Stare, bStaring ? 1.0f : 0.0f, DeltaSeconds, 4.0f);
	float Weight = 0.0f, Arm = 0.0f, Elbow = 0.0f, Bend = 0.0f, Twist = 0.0f;
	if (ClawLength > 0.0f)
	{
		// torn up and back, brought down hard (the second half of the way to the hit), then slowly let go
		ClawTime += DeltaSeconds;
		const float At = ClawTime / ClawLength;
		const float Up = ClawHit * 0.62f;
		if (At < Up)
		{
			const float K = FMath::SmoothStep(0.0f, 1.0f, At / Up);
			Weight = K;
			Arm = 148.0f * K;
			Elbow = 62.0f * K;
			Bend = -13.0f * K;
			Twist = 20.0f * K;
		}
		else if (At < ClawHit)
		{
			const float K = FMath::Square((At - Up) / (ClawHit - Up));
			Weight = 1.0f;
			Arm = FMath::Lerp(148.0f, 42.0f, K);
			Elbow = FMath::Lerp(62.0f, 8.0f, K);
			Bend = FMath::Lerp(-13.0f, 26.0f * ClawPower, K);
			Twist = FMath::Lerp(20.0f, -26.0f, K);
		}
		else
		{
			const float K = FMath::SmoothStep(0.0f, 1.0f, (At - ClawHit) / (1.0f - ClawHit));
			Weight = 1.0f - K;
			Arm = 42.0f * (1.0f - K);
			Elbow = 8.0f * (1.0f - K);
			Bend = 26.0f * ClawPower * (1.0f - K);
			Twist = -26.0f * (1.0f - K);
		}
		if (At >= 1.0f)
		{
			ClawLength = 0.0f;
		}
	}
	Flinch *= FMath::Exp(-ZombieFlinchDecay * DeltaSeconds);

	FKochZombieAnimProxy& Proxy = GetProxyOnGameThread<FKochZombieAnimProxy>();
	Proxy.Idle = Idle;
	Proxy.Walk = Walk;
	Proxy.Jog = Jog;
	Proxy.Clip = ActiveClip;
	Proxy.IdleTime = IdleTime;
	Proxy.Stride = Stride;
	Proxy.Moving = Moving;
	Proxy.Running = Running;
	Proxy.ClipTime = ClipTime;
	Proxy.ClipWeight = FMath::SmoothStep(0.0f, 1.0f, ClipWeight);
	Proxy.Posture = Posture;
	Proxy.ReachWeight = ReachWeight;
	Proxy.Scream = Scream;
	Proxy.Flinch = Flinch;
	Proxy.Clock = Clock;
	Proxy.Stare = Stare;
	Proxy.ClawWeight = Weight;
	Proxy.ClawLeft = bClawLeft ? Arm : 0.0f;
	Proxy.ClawRight = bClawRight ? Arm : 0.0f;
	Proxy.ClawElbow = Elbow;
	Proxy.ClawBend = Bend;
	Proxy.ClawTwist = bClawLeft == bClawRight ? 0.0f : bClawRight ? Twist : -Twist;
}
