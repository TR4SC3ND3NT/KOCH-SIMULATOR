// Per-enemy awareness: what the enemy knows about the player (sight, hearing, squad callouts, memory),
// its state (Unaware/Suspicious/Hunt/Engage/Search) and where it wants to stand. Lives on AKochEnemyCharacter;
// Koch StateTree nodes read it. Runs on a 0.1 s timer, no Tick. Spec: docs/design/enemies.md §3a

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Perception/AIPerceptionTypes.h"
#include "KochEnemyTypes.h"
#include "KochAwarenessComponent.generated.h"

class AAIController;
class AKochEnemyCharacter;
class UAIPerceptionComponent;
class UKochAwarenessComponent;

DECLARE_MULTICAST_DELEGATE_ThreeParams(FKochAwarenessStateChanged, UKochAwarenessComponent* /*Source*/, EKochAwareness /*OldState*/, EKochAwareness /*NewState*/);
/** A passive enemy was provoked (heard the player's gunfire); the owner of the scripted beat decides what happens. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FKochAwarenessProvoked, UKochAwarenessComponent* /*Source*/, const FVector& /*NoiseLocation*/);

UCLASS(ClassGroup = (Koch), meta = (BlueprintSpawnableComponent))
class KOCHSIMULATOR_API UKochAwarenessComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UKochAwarenessComponent();

	UFUNCTION(BlueprintPure, Category = "Koch|Awareness")
	EKochAwareness GetState() const { return State; }

	/** The player this enemy knows about (may be out of sight). */
	UFUNCTION(BlueprintPure, Category = "Koch|Awareness")
	AActor* GetTarget() const { return Target.Get(); }

	/** False while blinded or while the player is shielded (respawn grace, the gate beat), whatever the perception says. */
	UFUNCTION(BlueprintPure, Category = "Koch|Awareness")
	bool HasLineOfSight() const { return bInSight && !bBlinded && !bShielded; }

	FVector GetLastKnownLocation() const { return LastKnownLocation; }

	/** Seconds since the player was last seen or reported. */
	float GetKnowledgeAge() const;

	/** Where the enemy wants to be now; bumps GetGoalSerial() when it changes meaningfully. */
	FVector GetMoveGoal() const { return MoveGoal; }
	uint32 GetGoalSerial() const { return GoalSerial; }

	/** Hooks the controller's AIPerception (configures sight + hearing from the active tuning). */
	void BindToController(AAIController* Controller);
	void Unbind();

	/** Re-applies perception ranges after a difficulty change. */
	void ApplyPerceptionTuning();

	/** Squad radio: another enemy saw the player. */
	void ReceiveCallout(AActor* InTarget, const FVector& Location, const FVector& Velocity, double TimeSeen);

	/** A boss on the hunt (AKochEnemyCharacter::MakeBoss): always knows where his target is, comes into the open, no cover, no retreat. */
	void SetRelentless(bool bNewRelentless) { bRelentless = bNewRelentless; }

	/**
	 * Passive = scripted (gate guard questioning, incapacitated): still tracks sight, but never changes state on its own
	 * and ignores squad radio; the player's gunfire broadcasts OnProvoked instead. Turning it on drops to Unaware.
	 */
	void SetPassive(bool bNewPassive);
	bool IsPassive() const { return bPassive; }

	/** Ends passive mode and fights InTarget now: Engage if in sight, else Hunt at its true position. */
	void ForceEngage(AActor* InTarget);

	/** Site search or a found body: walk over and sweep around Location (no knowledge of the player). Ignored while fighting. */
	void ReceiveSearchOrder(const FVector& Location);

	/** The player's gunfire within earshot (population director, 40 m): passive enemies are provoked, others hunt the shot. */
	void HearGunfire(AActor* Shooter, const FVector& Location);

	/**
	 * Director's own line-of-sight check at close range (perception can miss a target, e.g. a stimuli source that was
	 * never registered): clear sight for CloseNoticeTime engages; losing it drops the sight it forced.
	 */
	void ReportDirectSight(AActor* InTarget, bool bVisible, float Seconds);

	/** Clear sight this long at close range always engages (s). */
	UPROPERTY(EditAnywhere, Category = "Koch|Awareness", meta = (ClampMin = 0, Units = "s"))
	float CloseNoticeTime = 0.5f;

	/** Forget the fight: Unaware, no exposure, no forced sight (player respawned). */
	void ResetToCalm();

	/** Below this share of health he falls back once, out of the line of fire, and calls for help. */
	UPROPERTY(EditAnywhere, Category = "Koch|Awareness", meta = (ClampMin = 0, ClampMax = 1))
	float RetreatHealthFraction = 0.35f;

	/** While engaged, close in on the target for Seconds (he is reloading). */
	void RequestRush(float Seconds);
	bool IsRushing() const;

	FKochAwarenessStateChanged OnStateChanged;
	FKochAwarenessProvoked OnProvoked;

	/** Only actors with this tag are hunted. */
	UPROPERTY(EditAnywhere, Category = "Koch|Awareness")
	FName TargetTag = FName("Player");

	/** Awareness update period (timer, not Tick). Footsteps arrive as hearing stimuli tagged "Footstep". */
	UPROPERTY(EditAnywhere, Category = "Koch|Awareness", meta = (ClampMin = 0.05, Units = "s"))
	float ThinkInterval = 0.1f;

	UPROPERTY(EditAnywhere, Category = "Koch|Awareness", meta = (ClampMin = 0, Units = "s"))
	float SuspiciousTime = 6.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Awareness", meta = (ClampMin = 0, Units = "cm"))
	float SearchRadius = 900.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Awareness", meta = (ClampMin = 1, ClampMax = 8))
	int32 SearchPointCount = 4;

	/** Re-evaluate the fighting position this often while engaged. */
	UPROPERTY(EditAnywhere, Category = "Koch|Awareness", meta = (ClampMin = 0.2, Units = "s"))
	float EngagePositionInterval = 1.0f;

	/** Multiplies the notice time while Unaware (calm patrols are slower to notice). 1 = tuning as is. */
	UPROPERTY(EditAnywhere, Category = "Koch|Awareness", meta = (ClampMin = 0.1))
	float CalmNoticeScale = 1.0f;

	/** An unaware enemy that half-notices the player turns Suspicious and walks over to look before engaging. */
	UPROPERTY(EditAnywhere, Category = "Koch|Awareness")
	bool bGlimpseMakesSuspicious = false;

	/** Share of the notice time after which a glimpse makes him Suspicious. */
	UPROPERTY(EditAnywhere, Category = "Koch|Awareness", meta = (ClampMin = 0.05, ClampMax = 1, EditCondition = "bGlimpseMakesSuspicious"))
	float GlimpseFraction = 0.45f;

	/** How close a rush goes to the target (cm). */
	UPROPERTY(EditAnywhere, Category = "Koch|Awareness", meta = (ClampMin = 0, Units = "cm"))
	float RushStopDistance = 250.0f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandlePerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);

	void Think();
	void SetState(EKochAwareness NewState);
	void UpdateGoal(double Now);
	void SetGoal(const FVector& NewGoal, bool bForce = false);
	void BuildSearchPoints();
	bool FindEngagePosition(const AActor& InTarget, FVector& OutLocation) const;
	FKochTargetBelief MakeBelief(double Now) const;
	AKochEnemyCharacter* GetEnemy() const;

	TWeakObjectPtr<UAIPerceptionComponent> Perception;
	TWeakObjectPtr<AActor> Target;

	EKochAwareness State = EKochAwareness::Unaware;
	double StateEnterTime = 0.0;

	FVector LastKnownLocation = FVector::ZeroVector;
	FVector LastKnownVelocity = FVector::ZeroVector;
	double LastSeenTime = -1.0e9;
	double LastCalloutTime = -1.0e9;
	bool bInSight = false;
	/** Accumulated "I see something" seconds; noticing needs NoticeTime. */
	float Exposure = 0.0f;

	FVector NoiseLocation = FVector::ZeroVector;
	TArray<FVector> SearchPoints;

	FVector MoveGoal = FVector::ZeroVector;
	uint32 GoalSerial = 0;
	double NextEngageEvalTime = 0.0;
	double RushUntil = 0.0;

	bool bPassive = false;
	bool bRelentless = false;
	/** Cached each Think from the owner's blinded tag. */
	bool bBlinded = false;
	/** bInSight was set by ReportDirectSight, not by perception. */
	bool bDirectSight = false;
	/** Cached each Think: UKochPopulationSubsystem::IsPlayerShielded. */
	bool bShielded = false;
	bool bRetreated = false;
	double RetreatUntil = 0.0;
	float CloseSightTime = 0.0f;

	FTimerHandle ThinkTimer;
};
