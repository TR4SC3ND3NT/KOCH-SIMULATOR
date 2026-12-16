// The KOCH hunter (identity TODO_LORE, lore question #8): a big enforcer who stalks the player across the campus between
// fights, in the manner of RE2's Mr. X. He cannot be killed in the prologue: hits wear down his toughness, and at zero he
// drops to a knee for a while, then walks off (the director's long breather). Heavy footsteps warn of him; pepper spray and
// flashbangs stop him for their duration. Shotgun blast at mid range after an audible rack, a crushing blow up close.
// UKochDirectorSubsystem spawns him, hints where to search and tells him when to back off; what he sees and hears is his
// own (perception via UKochAwarenessComponent). Own C++ loop on a 0.2 s timer (no StateTree, no Tick).
// BP_Enemy_Hunter (Scripts/Unreal/ai/setup_hunter.py) sets body, sounds and tuning. Owner: R3 AI; body R2.

#pragma once

#include "CoreMinimal.h"
#include "AI/KochEnemyCharacter.h"
#include "KochHunter.generated.h"

class UKochImpactEffectSet;
class USoundAttenuation;
class USoundBase;

UENUM(BlueprintType)
enum class EKochHunterState : uint8
{
	Stalk,       // walking to the director's area hint
	Investigate, // going to what he heard
	Chase,       // he sees the player (or just lost him)
	Attack,      // wind-up and strike
	Downed,      // toughness gone: on one knee, harmless
	Retreat      // sent backstage by the director
};

UCLASS(abstract)
class KOCHSIMULATOR_API AKochHunter : public AKochEnemyCharacter
{
	GENERATED_BODY()

public:
	AKochHunter();

	UFUNCTION(BlueprintPure, Category = "Koch|Hunter")
	EKochHunterState GetHunterState() const { return HunterState; }

	/** Chasing or striking: the director's menace gauge rises. */
	bool IsHunting() const { return HunterState == EKochHunterState::Chase || HunterState == EKochHunterState::Attack; }

	virtual float TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Damage he soaks before he goes down (a takedown counts triple). Player rifle body hit ~35. */
	UPROPERTY(EditAnywhere, Category = "Koch|Hunter", meta = (ClampMin = 1))
	float Toughness = 1400.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter", meta = (ClampMin = 1, Units = "s"))
	float DownedTime = 10.0f;

	/** Walking pace while searching; the player outruns him (run 600 cm/s). */
	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Movement", meta = (Units = "cm/s"))
	float StalkSpeed = 160.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Movement", meta = (Units = "cm/s"))
	float ChaseSpeed = 340.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Senses", meta = (Units = "cm"))
	float SightRange = 2800.0f;

	/** Half-angle of his view; inside NearSenseRange he notices the player in any direction. */
	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Senses", meta = (Units = "Degrees"))
	float SightHalfAngle = 70.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Senses", meta = (Units = "cm"))
	float NearSenseRange = 600.0f;

	/** He keeps chasing the last seen spot this long after losing sight. */
	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Senses", meta = (Units = "s"))
	float LoseSightGrace = 4.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Blast", meta = (Units = "cm"))
	float BlastRange = 1100.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Blast")
	int32 BlastPellets = 9;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Blast")
	float BlastPelletDamage = 13.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Blast", meta = (Units = "Degrees"))
	float BlastCone = 6.0f;

	/** From the rack to the shot: the player's cue to break line of sight. */
	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Blast", meta = (Units = "s"))
	float BlastWindup = 0.6f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Blast", meta = (Units = "s"))
	float BlastCooldown = 2.4f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Blow", meta = (Units = "cm"))
	float BlowRange = 170.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Blow")
	float BlowDamage = 150.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Blow", meta = (Units = "s"))
	float BlowWindup = 0.45f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Blow", meta = (Units = "s"))
	float BlowCooldown = 2.0f;

	/** Knock-back of the blow (cm/s). */
	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Blow", meta = (Units = "cm/s"))
	float BlowPush = 900.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Look")
	TObjectPtr<UAnimMontage> BlowMontage;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Look")
	TObjectPtr<UAnimMontage> DownedMontage;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Look")
	TObjectPtr<UKochImpactEffectSet> ImpactEffects;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Sound")
	TObjectPtr<USoundBase> RackSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Sound")
	TObjectPtr<USoundBase> BlastSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Sound")
	TObjectPtr<USoundBase> BlowSound;

	/** First time he sees the player (and after each return). */
	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Sound")
	TObjectPtr<USoundBase> SpotSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Sound")
	TObjectPtr<USoundBase> DownedSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Hunter|Sound")
	TObjectPtr<USoundAttenuation> SoundAttenuation;

private:
	enum class EAttack : uint8 { None, Blast, Blow };

	void Think();
	void SetHunterState(EKochHunterState NewState);
	void MoveTowards(const FVector& Goal, float Speed, double Now);
	void BeginAttack(EAttack Kind, APawn& Target);
	void ExecuteAttack();
	void FireBlastPellet(const FVector& Start, const FVector& Aim);
	void GoDown();
	void GetUp();
	bool CanSee(const APawn& Player) const;
	void PlayHunterSound(USoundBase* Sound, const FVector& Location) const;
	void StopStateTree();
	APawn* GetPlayer() const;

	FTimerHandle ThinkTimer;
	FTimerHandle AttackTimer;
	TWeakObjectPtr<APawn> AttackTarget;
	EKochHunterState HunterState = EKochHunterState::Stalk;
	EAttack PendingAttack = EAttack::None;
	FVector LastSeenLocation = FVector::ZeroVector;
	FVector CurrentGoal = FVector::ZeroVector;
	float ToughnessLeft = 0.0f;
	double LastSeenTime = -1.0e9;
	double NextRepathTime = 0.0;
	double NextBlastTime = 0.0;
	double NextBlowTime = 0.0;
	double DownedUntil = 0.0;
	double WaitUntil = 0.0;
	bool bSpotted = false;   // spotted the player since his last return (the roar plays once per appearance)
	bool bStateTreeStopped = false;
};
