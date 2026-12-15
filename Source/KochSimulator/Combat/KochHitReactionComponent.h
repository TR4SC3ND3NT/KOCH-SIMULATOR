// What a body does when hit: a directional flinch on the hit bone chain, a powered-ragdoll death that goes limp, blind coughing.
// Owner: AShooterNPC (all enemies; works on any ACharacter with a physics asset). Also holds UKochCorpseSubsystem (caps and freezes bodies).
// Method: additive Lyra hit-react montages (slot AdditiveHitReact) layered with Epic's physics-based hit reaction recipe
// (simulate the bodies below the hit chain under UPhysicalAnimationComponent motors, blend back). Deaths play a death clip as the
// motor target, then fade the motors (powered ragdoll, as in Epic's "Physical Animation" docs). Physics Control and Motion Warping
// would need a .uproject change; this uses engine modules only.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "PhysicsEngine/PhysicalAnimationComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "Combat/KochCombatTypes.h"
#include "KochHitReactionComponent.generated.h"

class UAnimMontage;
class UAnimSequenceBase;
class UKochImpactEffectSet;
class UNiagaraSystem;
class USkeletalMeshComponent;
class USoundBase;

/** Animations and sounds of hit reactions, shared by every enemy (DA_KochHitReactions). Clips are on the UE5 mannequin skeleton (compatible with our MetaHuman bodies). */
UCLASS(BlueprintType)
class KOCHSIMULATOR_API UKochHitReactionSet : public UDataAsset
{
	GENERATED_BODY()

public:

	/** Additive flinches by the side the hit came from (montages in the AdditiveHitReact slot). Back/Left/Right fall back to Front when empty. */
	UPROPERTY(EditAnywhere, Category="Flinch")
	TArray<TObjectPtr<UAnimMontage>> FlinchFront;

	UPROPERTY(EditAnywhere, Category="Flinch")
	TArray<TObjectPtr<UAnimMontage>> FlinchBack;

	UPROPERTY(EditAnywhere, Category="Flinch")
	TArray<TObjectPtr<UAnimMontage>> FlinchLeft;

	UPROPERTY(EditAnywhere, Category="Flinch")
	TArray<TObjectPtr<UAnimMontage>> FlinchRight;

	/** Big flinch: leg hits, knife hits, pepper spray in the face. Falls back to the side flinch when empty. */
	UPROPERTY(EditAnywhere, Category="Flinch")
	TArray<TObjectPtr<UAnimMontage>> FlinchHeavy;

	/** Death clips by the side the killing hit came from (full-body sequences; the dying body is pulled toward them). Back = falls forward. */
	UPROPERTY(EditAnywhere, Category="Death")
	TArray<TObjectPtr<UAnimSequenceBase>> DeathFront;

	UPROPERTY(EditAnywhere, Category="Death")
	TArray<TObjectPtr<UAnimSequenceBase>> DeathBack;

	UPROPERTY(EditAnywhere, Category="Death")
	TArray<TObjectPtr<UAnimSequenceBase>> DeathLeft;

	UPROPERTY(EditAnywhere, Category="Death")
	TArray<TObjectPtr<UAnimSequenceBase>> DeathRight;

	/** Optional: what a dying man's motors aim at once he is down (a writhing loop, e.g. Mixamo "Dying"); none: the end pose of his fall. */
	UPROPERTY(EditAnywhere, Category="Dying")
	TObjectPtr<UAnimSequenceBase> DyingLoop;

	/** Optional: kneeling hands-up loop (e.g. Mixamo "Surrender"); none: he kneels in his rifle pose with empty hands. */
	UPROPERTY(EditAnywhere, Category="Dying")
	TObjectPtr<UAnimSequenceBase> SurrenderLoop;

	/** Fine blood mist leaving a wound along the shot (the exit spray), X axis along the shot. Every damaging hit. */
	UPROPERTY(EditAnywhere, Category="Blood")
	TObjectPtr<UNiagaraSystem> BloodMist;

	/** Blood pool under the corpse (its BloodPool* fields) and wound decals; none: neither. */
	UPROPERTY(EditAnywhere, Category="Death")
	TObjectPtr<UKochImpactEffectSet> BloodEffects;

	/** Thud when a body hits the floor (optional). */
	UPROPERTY(EditAnywhere, Category="Death")
	TObjectPtr<USoundBase> BodyFallSound;

	/** Coughs while blinded by pepper spray, one at random every CoughInterval. */
	UPROPERTY(EditAnywhere, Category="Blind")
	TArray<TObjectPtr<USoundBase>> CoughSounds;

	/** Seconds between coughs, random in [X, Y]. */
	UPROPERTY(EditAnywhere, Category="Blind")
	FVector2D CoughInterval = FVector2D(0.9, 1.6);
};

UCLASS(ClassGroup=(Koch), meta=(BlueprintSpawnableComponent))
class KOCHSIMULATOR_API UKochHitReactionComponent : public UActorComponent
{
	GENERATED_BODY()

public:

	UKochHitReactionComponent();

	/** Non-lethal hit: directional additive flinch plus a physical shove of the hit chain (not the legs). */
	void PlayHitReaction(const FKochDamageInfo& Info);

	/**
	 * Exit mist along the shot, scaled by calibre and range (FKochDamageInfo::GetGoreScale), and for bullets an exit wound where the
	 * shot line leaves the body. Call for every damaging hit, lethal ones too.
	 */
	void PlayWoundEffects(const FKochDamageInfo& Info) const;

	/** Seconds the owner should not shoot after this hit (by zone and damage type). */
	float GetStaggerTime(const FKochDamageInfo& Info) const;

	/**
	 * Lethal hit. Headshot: limp at once. Takedown: held slump. Otherwise the death clip for the hit side drives motors that fade
	 * over DeathHoldTime + DeathLimpTime. The bullet's impulse is applied at the hit bone.
	 */
	void StartDeath(const FKochDamageInfo& Info);

	/**
	 * Lethal but not instant: he falls like StartDeath, but his motors settle at DyingTone instead of zero, so he can still move
	 * (UKochDyingComponent pushes his limbs). Ends with GoLimp.
	 */
	void StartDyingFall(const FKochDamageInfo& Info);

	/** The last of his strength fades over FadeTime (s); then a plain ragdoll, the blood pool, and the corpse may freeze. */
	void GoLimp(float FadeTime);

	/** The owner's movement at the moment of death (cm/s), set before StartDeath: a man shot while running falls on. */
	void SetCarriedVelocity(const FVector& Velocity) { CarriedVelocity = Velocity; }

	/**
	 * A hit on the dead body. While the ragdoll is still settling (its first frames) the hit's push is queued and applied with
	 * the death push (the rest of a shotgun's pellets); later the bullet's own impulse moves the body and this does nothing.
	 */
	void AddRagdollHit(const FKochDamageInfo& Info);

	/** Ends a flinch at once (no simulated chain left): a takedown is about to move the body. */
	void CancelFlinch();

	/** Plays the set's SurrenderLoop on the body; false when there is none. */
	bool PlaySurrenderPose() const;

	USkeletalMeshComponent* GetBody() const { return Mesh; }
	const UKochHitReactionSet* GetReactions() const { return Reactions; }

	/** Pepper spray: big flinch now, then coughs and small flinches until StopBlindReaction. */
	void StartBlindReaction();
	void StopBlindReaction();

	/** False when the owner has no physics asset (bullets then hit its capsule and no physical reactions play). */
	bool HasPhysicsBodies() const { return bHasBodies; }

	/** Ticks only while a flinch or a death is playing out. */
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Shared reaction set. Default: /Game/KochSimulator/Combat/DA_KochHitReactions (made by Scripts/Unreal/Combat/setup_kills.py). */
	UPROPERTY(EditAnywhere, Category="Reactions")
	TSoftObjectPtr<UKochHitReactionSet> ReactionSet;

	/** Root of the simulated chain for torso and head hits (arm and leg hits simulate only that limb, from its upper bone). */
	UPROPERTY(EditAnywhere, Category="Flinch")
	FName FlinchRootBone = FName("spine_02");

	/**
	 * Speed the hit part gains per point of damage (cm/s), capped by MaxFlinchPush. A velocity change, not an impulse: the same
	 * hit moves a 1 kg hand and a 20 kg chest alike (a raw impulse whipped hands and heads at tens of m/s).
	 */
	UPROPERTY(EditAnywhere, Category="Flinch", meta=(ClampMin=0, Units="cm/s"))
	float FlinchPushPerDamage = 4.0f;

	UPROPERTY(EditAnywhere, Category="Flinch", meta=(ClampMin=0, Units="cm/s"))
	float MaxFlinchPush = 250.0f;

	/** Seconds fully physical before blending back. */
	UPROPERTY(EditAnywhere, Category="Flinch", meta=(ClampMin=0, Units="s"))
	float FlinchHoldTime = 0.1f;

	/** Seconds to blend back to animation. */
	UPROPERTY(EditAnywhere, Category="Flinch", meta=(ClampMin=0.01, Units="s"))
	float FlinchRecoverTime = 0.3f;

	/** Motors pulling the simulated chain back to its animated pose. */
	UPROPERTY(EditAnywhere, Category="Flinch")
	FPhysicalAnimationData FlinchDrive;

	/** No shooting after a hit (s), by zone. Legs also buckle the knee (AShooterNPC). */
	UPROPERTY(EditAnywhere, Category="Flinch", meta=(ClampMin=0, Units="s"))
	float TorsoStaggerTime = 0.35f;

	UPROPERTY(EditAnywhere, Category="Flinch", meta=(ClampMin=0, Units="s"))
	float ArmStaggerTime = 0.6f;

	UPROPERTY(EditAnywhere, Category="Flinch", meta=(ClampMin=0, Units="s"))
	float LegStaggerTime = 0.9f;

	UPROPERTY(EditAnywhere, Category="Death")
	FName RagdollRootBone = FName("pelvis");

	UPROPERTY(EditAnywhere, Category="Death")
	FName RagdollCollisionProfile = FName("Ragdoll");

	/** Speed the whole body gains along the killing shot (cm/s), times the hit's gore scale (calibre x closeness, 0.5..2). */
	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0, Units="cm/s"))
	float DeathBodyPush = 60.0f;

	/** Extra speed of the hit part (cm/s), times the gore scale, capped by MaxDeathHitPush (head: 0.6 of it). */
	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0, Units="cm/s"))
	float DeathHitPush = 180.0f;

	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0, Units="cm/s"))
	float MaxDeathHitPush = 350.0f;

	/** Cap on the whole-body push of all hits landing as he dies (a shotgun's pellets add up), cm/s. */
	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0, Units="cm/s"))
	float MaxDeathBodyPush = 300.0f;

	/**
	 * The legs give at death (cm/s): the pelvis drops and the knees go forward, so he folds at once instead of standing on
	 * straight legs until he topples.
	 */
	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0, Units="cm/s"))
	float DeathKneeBuckle = 120.0f;

	/** Joint friction of a dead body (damping of the joints' relative spin, 1/s): limbs swing and settle instead of flailing. */
	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0))
	float RagdollJointFriction = 1.0f;

	/** Fastest a body may be pushed out of the floor, a gun or another body it overlaps (cm/s). Unlimited, feet were launched. */
	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0, Units="cm/s"))
	float RagdollMaxDepenetration = 120.0f;

	/**
	 * Seconds after a ragdoll starts during which no body may move faster than RagdollSettleMaxSpeed (plus the carried speed).
	 * The animated pose bends some joints past the physics asset's limits; the first solver steps snap them back, and that
	 * correction used to leave as 5-30 m/s on a neck or a toe.
	 */
	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0, Units="s"))
	float RagdollSettleTime = 0.15f;

	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0, Units="cm/s"))
	float RagdollSettleMaxSpeed = 450.0f;

	/** Fastest any ragdoll body may spin (degrees/s): a limb swings, it does not propeller. */
	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0))
	float RagdollMaxSpin = 1500.0f;

	/** Seconds the motors stay at full strength (the death clip reads), then they fade over DeathLimpTime. */
	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0, Units="s"))
	float DeathHoldTime = 0.15f;

	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0.01, Units="s"))
	float DeathLimpTime = 0.35f;

	/** Headshot: no hold, the motors fade over this (s); he folds where he stands. */
	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0.01, Units="s"))
	float HeadshotLimpTime = 0.25f;

	/** Takedown: the victim is held in the death pose longer before slumping. */
	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0, Units="s"))
	float TakedownHoldTime = 0.6f;

	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0.01, Units="s"))
	float TakedownLimpTime = 0.6f;

	/** Motors at the moment of death; their strength fades to zero. Weaker than the flinch so the shot can move the body. */
	UPROPERTY(EditAnywhere, Category="Death")
	FPhysicalAnimationData DeathDrive;

	/** Muscle tone left in a dying body (share of DeathDrive): enough to lift a hand, too little to stand. */
	UPROPERTY(EditAnywhere, Category="Dying", meta=(ClampMin=0, ClampMax=1))
	float DyingTone = 0.12f;

	/** Seconds the dying fall takes to settle to DyingTone. */
	UPROPERTY(EditAnywhere, Category="Dying", meta=(ClampMin=0.1, Units="s"))
	float DyingFallTime = 0.9f;

	/** Seconds after death before the pool starts, so the body has come to rest. */
	UPROPERTY(EditAnywhere, Category="Death", meta=(ClampMin=0, Units="s"))
	float BloodPoolDelay = 1.5f;

private:

	enum class EState : uint8
	{
		Idle,
		FlinchHold,
		FlinchRecover,
		Dying,    // motors fading from 1 to EndTone
		Downed,   // dying, resting at EndTone (no tick)
		Limping,  // GoLimp: from StartTone to 0
		Dead
	};

	/** Shared by StartDeath and StartDyingFall: ragdoll on, clip as motor target, push along the shot. */
	void BeginRagdoll(const FKochDamageInfo& Info, bool bInstant, bool bTakedown);

	/**
	 * Makes the physics asset safe to simulate, whatever its author left in it: joints that close a loop (a pelvis -> calf joint
	 * beside pelvis -> thigh -> calf) are removed, joint drives toward the reference pose become plain joint friction, overlaps
	 * resolve slowly, small parts use CCD. Runs at BeginPlay and again before a ragdoll (physics state may have been rebuilt).
	 */
	void PrepareRagdoll() const;

	/** Changes Bone's speed by Speed (cm/s) along Direction, applied at Location (off-centre hits also turn it). */
	void PushBody(FName Bone, const FVector& Direction, float Speed, const FVector& Location) const;

	/** RagdollSettleTime: slows any body faster than the settle cap down to it. */
	void ClampBodySpeeds() const;

	/** After the first settle frames: the death push, the queued hits and the knee buckle. */
	void ApplyDeathPushes();

	/** One push waiting for the ragdoll to settle. */
	struct FPendingPush
	{
		FName Bone;
		FVector Location;
		FVector Direction;
		float Gore = 1.0f;
		bool bHead = false;
	};

	/** Montage for this side; empty side falls back to Front. */
	UAnimMontage* PickFlinch(EKochHitSide Side, bool bHeavy) const;

	UAnimSequenceBase* PickDeath(EKochHitSide Side) const;

	/** Runs the physical-animation update in our tick, only when the mesh's pose is available this frame (engine assert guard). */
	void DrivePhysicalAnimation(float DeltaTime, ELevelTick TickType);

	/** Bone whose bodies simulate for a hit on Bone in Zone (the upper arm for arm hits). */
	FName FindFlinchRoot(EKochHitZone Zone, FName Bone) const;

	/** Simulated chain off, blend weight back to 0. */
	void EndFlinch();

	void SpawnBloodPool();
	void PlayBodyFall();
	void Cough();

	UPROPERTY(Transient)
	TObjectPtr<UKochHitReactionSet> Reactions;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Mesh;

	UPROPERTY(Transient)
	TObjectPtr<UPhysicalAnimationComponent> PhysicalAnimation;

	EState State = EState::Idle;

	/** Seconds in the current state. */
	float StateTime = 0.0f;

	/** Motor timing of the death in progress; strength goes from 1 (StartTone when limping) to EndTone. */
	float HoldTime = 0.0f;
	float LimpTime = 0.0f;
	float StartTone = 1.0f;
	float EndTone = 0.0f;

	/** Chain simulating during the current flinch. */
	FName ActiveFlinchRoot;

	/** Bone the pool spreads from (the head for headshots, else the chest). */
	FName PoolBone;

	FVector CarriedVelocity = FVector::ZeroVector;

	/** Seconds of RagdollSettleTime left. */
	float SettleTimeLeft = 0.0f;

	/** Ticks left in which every body is reset to CarriedVelocity (the joints snap back from the animated pose meanwhile). */
	int32 SettleFrames = 0;

	TArray<FPendingPush, TInlineAllocator<12>> PendingPushes;

	/** The pending pushes include the knee buckle (not for takedowns: the victim is held). */
	bool bBuckleKnees = false;

	bool bHasBodies = false;

	FTimerHandle BloodPoolTimer;
	FTimerHandle BodyFallTimer;
	FTimerHandle CoughTimer;
};

/**
 * Bodies left in the world. Caps simulating ragdolls (oldest are frozen early), freezes settled ones (bodies asleep, mesh tick off,
 * so a corpse costs almost nothing), wakes them when shot, and past MaxCorpses removes the oldest one not on screen.
 */
UCLASS()
class KOCHSIMULATOR_API UKochCorpseSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:

	/** bDying: still bleeding out; never frozen and counted against MaxDying until SetDying(false). */
	void AddCorpse(AActor* Corpse, USkeletalMeshComponent* Body, bool bDying = false);

	void SetDying(const AActor* Corpse, bool bDying);

	/** Room for one more slow death (MaxDying). */
	bool CanStartDying() const;

	/** Counts for koch.CombatStats. */
	void GetStats(int32& OutSimulating, int32& OutFrozen, int32& OutDying) const;

	/** Men bleeding out at once: each runs timers and a full ragdoll. */
	static constexpr int32 MaxDying = 3;

	/** A frozen corpse was hit: let it simulate again until it settles. */
	void WakeCorpse(AActor* Corpse);

protected:

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Deinitialize() override;

private:

	struct FCorpse
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<USkeletalMeshComponent> Body;
		double SettleStart = 0.0;
		int32 SlowChecks = 0;
		bool bFrozen = false;
		bool bDying = false;
	};

	void CheckCorpses();
	void Freeze(FCorpse& Corpse);
	void Unfreeze(FCorpse& Corpse);
	void EnsureTimer();

	/** Oldest first. */
	TArray<FCorpse> Corpses;

	FTimerHandle CheckTimer;

	/** Sleeping corpses cost almost nothing; the cap bounds skinned-mesh draw cost and memory. */
	static constexpr int32 MaxCorpses = 24;

	/** Ragdolls simulating at once; the oldest beyond this are frozen early. */
	static constexpr int32 MaxActiveRagdolls = 6;

	/** Seconds between settle checks. */
	static constexpr float CheckInterval = 0.25f;

	/** A body slower than this (cm/s) for SettleChecks checks in a row is at rest. */
	static constexpr float SettleSpeed = 12.0f;
	static constexpr int32 SettleChecks = 3;

	/** Seconds after which a still-twitching ragdoll is frozen anyway. */
	static constexpr double MaxSimulateTime = 10.0;

	/** Minimum seconds before a body may be frozen: longer than any held death pose, so the slump plays out. */
	static constexpr double MinSimulateTime = 2.0;
};
