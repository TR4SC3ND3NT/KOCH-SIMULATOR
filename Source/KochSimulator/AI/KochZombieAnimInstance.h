// Body animation of the zombies and the giant, without an animation Blueprint: idle, walk and jog of the unarmed set mixed by
// speed with their strides in step, one-shot clips (claws, jumps, slams) faded in and out instead of snapping, and a posture
// on top: hunched back, hanging head, arms reaching for the player, a limp, a flinch where he is hit, a thrown-back scream.
// The clips are stock takes; the posture is what makes them read as dead men until there is motion capture.
// Set on the body by UKochZombieComponent and AKochBrute. Owner: R2 animation.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "KochZombieAnimInstance.generated.h"

class UAnimSequenceBase;

/** How one kind of zombie carries himself (degrees unless noted). */
struct FKochZombiePosture
{
	float Hunch = 22.0f;        // the spine bent forward
	float HeadHang = 10.0f;     // the head dropped on top of that (negative: raised to look ahead)
	float HeadTilt = 12.0f;     // and lolling to one side
	float Reach = 45.0f;        // both arms lifted forward while he comes for the player
	float ReachSplit = 18.0f;   // one arm higher than the other
	float Sway = 5.0f;          // side to side with every step
	float Limp = 0.10f;         // 0..0.25: share of the stride one leg drags behind
};

USTRUCT()
struct FKochZombieAnimProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FKochZombieAnimProxy() = default;
	explicit FKochZombieAnimProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	TObjectPtr<UAnimSequenceBase> Idle = nullptr;
	TObjectPtr<UAnimSequenceBase> Walk = nullptr;
	TObjectPtr<UAnimSequenceBase> Jog = nullptr;
	TObjectPtr<UAnimSequenceBase> Clip = nullptr;
	float IdleTime = 0.0f;
	float Stride = 0.0f;        // 0..1 of the walk / jog cycle
	float Moving = 0.0f;        // 0 idle, 1 full stride
	float Running = 0.0f;       // 0 walk, 1 jog
	float ClipTime = 0.0f;
	float ClipWeight = 0.0f;
	FKochZombiePosture Posture;
	float ReachWeight = 0.0f;
	float Scream = 0.0f;
	FVector2f Flinch = FVector2f::ZeroVector;   // degrees: X back, Y to his right
	float Clock = 0.0f;
	float Stare = 0.0f;         // 0..1: the head lifted to the player's face
	float ClawWeight = 0.0f;    // 0..1 over reach and sway
	float ClawLeft = 0.0f;      // degrees the arms are lifted by the claw
	float ClawRight = 0.0f;
	float ClawElbow = 0.0f;
	float ClawBend = 0.0f;      // of the spine, forward
	float ClawTwist = 0.0f;     // of the spine, about the vertical

protected:
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	void Sample(const UAnimSequenceBase& Sequence, float Time, FPoseContext& Out) const;
	static void Mix(FPoseContext& Base, FPoseContext& Other, float OtherWeight);
	void ApplyPosture(FCompactPose& Pose) const;
};

UCLASS(Transient, NotBlueprintable)
class KOCHSIMULATOR_API UKochZombieAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** Crawlers and others with their own gait: clips for standing and moving, and the speed (cm/s) the moving one was made at. */
	void SetGait(UAnimSequenceBase* InIdle, UAnimSequenceBase* InWalk, UAnimSequenceBase* InJog, float InWalkSpeed, float InJogSpeed);

	/** One clip over the walk, faded in and out; Hold seconds cut it short (0 = to its end). */
	void PlayClip(UAnimSequenceBase* Clip, float Rate = 1.0f, float FadeIn = 0.12f, float FadeOut = 0.25f, float Hold = 0.0f);
	void StopClip(float FadeOut = 0.2f);

	/** Knocked by a hit: Push is the world direction of the blow, Degrees how far he bends. */
	void AddFlinch(const FVector& Push, float Degrees);

	/** Head thrown back, arms out, shaking, for Seconds. */
	void StartScream(float Seconds);

	void SetReaching(bool bReach) { bReaching = bReach; }

	/** He looks up into the player's face instead of hanging his head. */
	void SetStaring(bool bStare) { bStaring = bStare; }

	/** A claw: arms torn up and brought down, landing at HitAt of Seconds; the legs keep their walk. Power 1 = a man's. */
	void StartClaw(bool bLeft, bool bRight, float Seconds, float HitAt, float Power = 1.0f);

	FKochZombiePosture Posture;

protected:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> Idle;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> Walk;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> Jog;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> ActiveClip;

	float WalkSpeed = 300.0f;
	float JogSpeed = 600.0f;
	float ClipRate = 1.0f;
	float ClipTime = 0.0f;
	float ClipEnd = 0.0f;       // s in the clip where it fades out
	float ClipFadeIn = 0.12f;
	float ClipFadeOut = 0.25f;
	float ClipWeight = 0.0f;
	float IdleTime = 0.0f;
	float Stride = 0.0f;
	float SmoothSpeed = 0.0f;
	float ReachWeight = 0.0f;
	float Scream = 0.0f;
	float ScreamLeft = 0.0f;
	FVector2f Flinch = FVector2f::ZeroVector;
	float Clock = 0.0f;
	float Stare = 0.0f;
	float ClawTime = 0.0f;
	float ClawLength = 0.0f;    // s, 0 = none
	float ClawHit = 0.4f;       // 0..1 of it
	float ClawPower = 1.0f;
	bool bClawLeft = false;
	bool bClawRight = false;
	bool bStaring = false;
	bool bReaching = false;
	bool bStarted = false;
};
