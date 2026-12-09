// Slow deaths and surrender. Some lethal torso and limb hits leave a man dying: he falls into a weak powered ragdoll, then
// clutches the wound, reaches out, drags himself a little away from the shooter (leaving a blood trail), breathes wet and calls
// for help, and bleeds out over BleedOutTime. A knee shot may make him kneel and beg instead. Owner: AShooterNPC, which owns
// the life/death bookkeeping; this component only acts. Timers, no Tick; at most UKochCorpseSubsystem::MaxDying at once.
// Method: Euphoria-style "active ragdoll" lite: velocity impulses on single bodies against weak physical-animation motors.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Combat/KochCombatTypes.h"
#include "Combat/KochVoice.h"
#include "KochDyingComponent.generated.h"

class UKochHitReactionComponent;
class UKochStatusComponent;
class USkeletalMeshComponent;

UCLASS(ClassGroup=(Koch), meta=(BlueprintSpawnableComponent))
class KOCHSIMULATOR_API UKochDyingComponent : public UActorComponent
{
	GENERATED_BODY()

public:

	UKochDyingComponent();

	/** Rolls whether this lethal hit leaves him dying instead of dead (never headshots, takedowns or point-blank big rounds). */
	bool ShouldDieSlowly(const FKochDamageInfo& Info) const;

	/** Starts the bleed-out after UKochHitReactionComponent::StartDyingFall. Attacker: who he reaches toward and crawls from. */
	void StartDying(const FKochDamageInfo& Info, const AActor* Attacker);

	/** Bled out: his last strength fades (GoLimp), then OnBledOut. */
	void BleedOut();

	/** Finished off while dying: stops at once without fading (the owner starts the final ragdoll). */
	void StopDying();

	bool IsDying() const { return bDying; }

	/** Rolls whether a non-lethal knee or shin shot makes him give up. */
	bool ShouldSurrender(const FKochDamageInfo& Info) const;

	/** Begging loop while surrendered (the owner kneels him and drops the gun). Stopped by StopDying/BleedOut or EndPlay. */
	void StartSurrenderPleas();
	void StopSurrenderPleas();

	/** Voice and pitch of the owner (set by AShooterNPC). */
	void SetVoice(const UKochVoiceSet* Set, float Pitch) { Voice = Set; VoicePitch = Pitch; }

	/** He is dead now (bled out); the owner tags the corpse. */
	FSimpleMulticastDelegate OnBledOut;

protected:

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Share of lethal torso hits (and of lethal arm and leg hits) that leave him dying. */
	UPROPERTY(EditAnywhere, Category="Dying", meta=(ClampMin=0, ClampMax=1))
	float DyingChanceTorso = 0.3f;

	UPROPERTY(EditAnywhere, Category="Dying", meta=(ClampMin=0, ClampMax=1))
	float DyingChanceLimb = 0.55f;

	/** Seconds from the fall to the last breath, random in [X, Y]. */
	UPROPERTY(EditAnywhere, Category="Dying")
	FVector2D BleedOutTime = FVector2D(7.0, 12.0);

	/** Seconds between efforts (clutch, reach, crawl, spasm) at full strength; they slow as he weakens. */
	UPROPERTY(EditAnywhere, Category="Dying")
	FVector2D EffortInterval = FVector2D(0.6, 1.1);

	/** Share of dying men who try to crawl away, and how far at most (cm). */
	UPROPERTY(EditAnywhere, Category="Dying", meta=(ClampMin=0, ClampMax=1))
	float CrawlChance = 0.5f;

	UPROPERTY(EditAnywhere, Category="Dying", meta=(ClampMin=0, Units="cm"))
	float MaxCrawlDistance = 220.0f;

	/** Velocity kicks (cm/s) of one effort at full strength: chest and hand of a crawl pull, a hand to the wound, a hand reaching out. */
	UPROPERTY(EditAnywhere, Category="Dying", meta=(ClampMin=0, Units="cm/s"))
	float CrawlChestSpeed = 150.0f;

	UPROPERTY(EditAnywhere, Category="Dying", meta=(ClampMin=0, Units="cm/s"))
	float CrawlHandSpeed = 260.0f;

	UPROPERTY(EditAnywhere, Category="Dying", meta=(ClampMin=0, Units="cm/s"))
	float ClutchSpeed = 240.0f;

	UPROPERTY(EditAnywhere, Category="Dying", meta=(ClampMin=0, Units="cm/s"))
	float ReachSpeed = 330.0f;

	/** A drop of blood every this many cm he drags himself (cm), and its radius range (cm). */
	UPROPERTY(EditAnywhere, Category="Dying", meta=(ClampMin=5, Units="cm"))
	float TrailSpacing = 28.0f;

	UPROPERTY(EditAnywhere, Category="Dying")
	FVector2D TrailDropRadius = FVector2D(9.0, 16.0);

	/** Share of non-lethal shin shots (and thigh shots) that make him surrender. */
	UPROPERTY(EditAnywhere, Category="Surrender", meta=(ClampMin=0, ClampMax=1))
	float SurrenderChanceShin = 0.35f;

	UPROPERTY(EditAnywhere, Category="Surrender", meta=(ClampMin=0, ClampMax=1))
	float SurrenderChanceThigh = 0.12f;

	/** Seconds between pleas, random in [X, Y]. */
	UPROPERTY(EditAnywhere, Category="Surrender")
	FVector2D PleaInterval = FVector2D(3.0, 5.5);

private:

	void Effort();
	void Plea();
	void CrawlPull(USkeletalMeshComponent& Body, float Strength);
	void Clutch(USkeletalMeshComponent& Body, float Strength) const;
	void Reach(USkeletalMeshComponent& Body, float Strength) const;
	void Spasm(USkeletalMeshComponent& Body, float Strength) const;
	void DropTrail(const FVector& Pelvis);
	void Kick(USkeletalMeshComponent& Body, FName Bone, const FVector& VelocityChange) const;
	float Speak(EKochVoiceCue Cue) const;

	UPROPERTY(Transient)
	TObjectPtr<UKochHitReactionComponent> HitReaction;

	UPROPERTY(Transient)
	TObjectPtr<UKochStatusComponent> Status;

	UPROPERTY(Transient)
	TObjectPtr<const UKochVoiceSet> Voice;

	TWeakObjectPtr<const AActor> AttackerActor;
	FTimerHandle EffortTimer;
	FTimerHandle BleedTimer;
	FTimerHandle PleaTimer;

	/** Where his wound is (bone) and where he crawls (unit, horizontal). */
	FName WoundBone;
	FVector CrawlDirection = FVector::ZeroVector;
	FVector LastTrailPoint = FVector::ZeroVector;
	FVector AttackerLocation = FVector::ZeroVector;

	double DyingStart = 0.0;
	float BleedTime = 8.0f;
	float CrawlLeft = 0.0f;
	float VoicePitch = 1.0f;
	bool bDying = false;
	bool bCalledForHelp = false;
	bool bLeftHand = false;
	bool bChoking = false;
};
