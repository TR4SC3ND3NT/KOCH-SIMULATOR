// First boss (a KOCH security chief, identity TODO_LORE): a riot shield blocks frontal fire (sparks, clang); right before
// every attack his visor light flares with an audio cue, the only frontal opening, and a hit then staggers him (agent 1's
// knife takes down staggered enemies). Shotgun blast up close, carbine bursts at range, backsteps and dashes to keep his
// range, releases K9 dogs at health thresholds. Own C++ fight loop (no StateTree), ticks only while fighting.
// Spawned by AKochBossArena; the Blueprint child (Scripts/Unreal/ai/setup_boss.py) sets body, sounds and tuning.

#pragma once

#include "CoreMinimal.h"
#include "AI/KochEnemyCharacter.h"
#include "KochBoss.generated.h"

class AKochK9;
class UKochImpactEffectSet;
class UPointLightComponent;
class USoundAttenuation;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class EKochBossState : uint8
{
	Dormant,     // spawned, waiting for StartFight
	Reposition,  // keeping his range, shield up
	Telegraph,   // visor flare + cue: shield down, a hit staggers him
	Attack,      // shotgun blast or carbine burst
	Recover,     // short pause after the attack
	Stagger,     // punish window: open from every side, knife takedown possible
	Dead
};

UCLASS(abstract)
class KOCHSIMULATOR_API AKochBoss : public AKochEnemyCharacter
{
	GENERATED_BODY()

public:
	AKochBoss();

	/** Starts the fight against InTarget (the player). */
	void StartFight(APawn* InTarget);

	UFUNCTION(BlueprintPure, Category = "Koch|Boss")
	EKochBossState GetBossState() const { return BossState; }

	/** Dogs he released that are still around (the arena clears them on a reset). */
	const TArray<TWeakObjectPtr<AKochK9>>& GetDogs() const { return Dogs; }

	virtual float TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;
	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Riot shield in front of his left side (placeholder slab until a model exists). Blocks bullets physically. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Boss")
	TObjectPtr<UStaticMeshComponent> ShieldMesh;

	/** Visor / helmet light: dark while fighting, flares during the telegraph. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Boss")
	TObjectPtr<UPointLightComponent> VisorLight;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss")
	FText BossName;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss")
	TSubclassOf<AKochK9> K9Class;

	/** Health shares at which he whistles for a dog (one per threshold). */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss")
	TArray<float> K9HealthThresholds;

	/** Shield up while his shield arm is relaxed (cm, relative to the capsule). */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Shield")
	FTransform ShieldUpTransform;

	/** Shield lowered to the side during the telegraph. */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Shield")
	FTransform ShieldDownTransform;

	/** Hits from inside this half-angle in front of him are blocked unless he is telegraphing or staggered. */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Shield", meta = (ClampMin = 0, ClampMax = 180, Units = "Degrees"))
	float ShieldHalfAngle = 75.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Range", meta = (Units = "cm"))
	float PreferredRangeMin = 600.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Range", meta = (Units = "cm"))
	float PreferredRangeMax = 1400.0f;

	/** Closer than this the attack is the shotgun, else the carbine. */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Range", meta = (Units = "cm"))
	float ShotgunRange = 700.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Timing", meta = (Units = "s"))
	float RepositionTimeMin = 1.2f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Timing", meta = (Units = "s"))
	float RepositionTimeMax = 2.2f;

	/** Length of the telegraph: the punish window. */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Timing", meta = (Units = "s"))
	float TelegraphTime = 0.65f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Timing", meta = (Units = "s"))
	float RecoverTime = 0.7f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Timing", meta = (Units = "s"))
	float StaggerTime = 2.8f;

	/** Launch speed of a dash or backstep (cm/s). */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Movement", meta = (Units = "cm/s"))
	float DashSpeed = 1400.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Movement", meta = (ClampMin = 0, ClampMax = 1))
	float DashChance = 0.45f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Attack")
	int32 ShotgunPellets = 9;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Attack")
	float ShotgunPelletDamage = 8.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Attack", meta = (Units = "Degrees"))
	float ShotgunCone = 7.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Attack")
	int32 CarbineShots = 3;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Attack")
	float CarbineDamage = 12.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Attack", meta = (Units = "Degrees"))
	float CarbineCone = 2.5f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Attack", meta = (Units = "s"))
	float CarbineInterval = 0.12f;

	/** A knife takedown on the staggered boss takes this share of his max health (finishes him below it). */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Attack", meta = (ClampMin = 0, ClampMax = 1))
	float TakedownHealthShare = 0.3f;

	/** Optional heavy flinch played on the stagger (agent 1's status reaction plays anyway). */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Look")
	TObjectPtr<UAnimMontage> StaggerMontage;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Look")
	FLinearColor TelegraphColor = FLinearColor(1.0f, 0.55f, 0.05f);

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Sound")
	TObjectPtr<USoundBase> TelegraphSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Sound")
	TObjectPtr<USoundBase> ShieldBlockSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Sound")
	TObjectPtr<USoundBase> ShotgunSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Sound")
	TObjectPtr<USoundBase> CarbineSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Sound")
	TObjectPtr<USoundBase> StaggerSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Sound")
	TObjectPtr<USoundBase> WhistleSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Sound")
	TObjectPtr<USoundAttenuation> SoundAttenuation;

	/** Sparks on the shield and bullet impacts (DA_KochImpactEffects). */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Look")
	TObjectPtr<UKochImpactEffectSet> ImpactEffects;

	// Phases (story events "Boss.Phase2" and "Boss.Enraged" for the PA, music and the director).

	/** Health share at which the shield breaks off (phase 2): nothing is blocked any more and his tempo rises. */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Phases", meta = (ClampMin = 0, ClampMax = 1))
	float ShieldBreakHealth = 0.5f;

	/** Share of damage he takes without the shield, so phase 2 lasts about as long as phase 1. */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Phases", meta = (ClampMin = 0.05, ClampMax = 1))
	float BrokenShieldDamageScale = 0.55f;

	/** Phase 2 scales his reposition and telegraph times by this (lower = faster). */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Phases", meta = (ClampMin = 0.3, ClampMax = 1))
	float Phase2TempoScale = 0.75f;

	/** Health share at which he enrages: longer carbine bursts and more dashes. */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Phases", meta = (ClampMin = 0, ClampMax = 1))
	float EnrageHealth = 0.2f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Phases")
	int32 EnragedExtraCarbineShots = 2;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Phases", meta = (ClampMin = 0, ClampMax = 1))
	float EnragedDashChance = 0.75f;

	/** Plays when the shield breaks (falls back to the block clang, pitched down). */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss|Sound")
	TObjectPtr<USoundBase> ShieldBreakSound;

private:
	void BreakShield(const FVector& HitDirection);
	void Enrage();
	float Tempo() const { return bShieldBroken ? Phase2TempoScale : 1.0f; }
	void NotifyBossEvent(FName EventName) const;
	void SetBossState(EKochBossState NewState, float Duration);
	void BeginReposition();
	void UpdateReposition(float DeltaSeconds);
	void BeginTelegraph();
	void BeginAttack();
	void UpdateAttack();
	void FireShot(float Damage, float ConeDegrees);
	void BeginStagger();
	void ReleaseK9();
	void SetShieldUp(bool bUp);
	void UpdateHealthBar() const;
	void PlayBossSound(USoundBase* Sound, const FVector& Location) const;
	void StopStateTree();
	bool HasLineOfSight() const;
	bool IsFromFront(const FVector& Source) const;
	FVector GetMuzzleLocation() const;

	TWeakObjectPtr<APawn> FightTarget;
	TArray<TWeakObjectPtr<AKochK9>> Dogs;
	EKochBossState BossState = EKochBossState::Dormant;
	double StateUntil = 0.0;
	double NextMoveTime = 0.0;
	double NextShotTime = 0.0;
	int32 ShotsLeft = 0;
	int32 NextK9Threshold = 0;
	bool bShotgunAttack = false;
	bool bDashed = false;
	bool bStateTreeStopped = false;
	bool bShieldBroken = false;
	bool bEnraged = false;
};
