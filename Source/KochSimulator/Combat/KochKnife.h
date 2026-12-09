// Combat knife (slot Melee): LMB stabs and slashes in turn with a short reach sweep, hit-stop on both bodies, a view jolt,
// flesh sound and blood. On an unaware, blinded or turned-away enemy it is a takedown: the victim is pulled into place,
// stabbed and slumps (instant kill). Procedural first-person motion (no arm clip yet). Used by the inventory (agent 2) and koch.Equip.

#pragma once

#include "CoreMinimal.h"
#include "Combat/KochHandItem.h"
#include "KochKnife.generated.h"

class AShooterNPC;
class UKochImpactEffectSet;
class USoundBase;
struct FHitResult;

UCLASS()
class KOCHSIMULATOR_API AKochKnife : public AKochHandItem
{
	GENERATED_BODY()

public:

	AKochKnife();

	//~Begin IKochEquippable
	virtual void StartPrimaryUse() override;
	virtual void OnUnequipped() override;
	//~End IKochEquippable

protected:

	virtual void UpdatePose(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Damage of a stab / a slash before the zone multiplier (enemies have ~100 HP; a head hit kills). */
	UPROPERTY(EditAnywhere, Category="Knife", meta=(ClampMin=0))
	float StabDamage = 60.0f;

	UPROPERTY(EditAnywhere, Category="Knife", meta=(ClampMin=0))
	float SlashDamage = 45.0f;

	/** Sweep length from the eye (cm): arm plus blade. */
	UPROPERTY(EditAnywhere, Category="Knife", meta=(ClampMin=50, Units="cm"))
	float Reach = 165.0f;

	/** Sweep radius (cm): forgiving, like every melee game. */
	UPROPERTY(EditAnywhere, Category="Knife", meta=(ClampMin=1, Units="cm"))
	float SweepRadius = 12.0f;

	/** Attack phases (s): wind-up, strike (the hit lands at its start), recovery. */
	UPROPERTY(EditAnywhere, Category="Knife", meta=(ClampMin=0.01, Units="s"))
	float WindupTime = 0.07f;

	UPROPERTY(EditAnywhere, Category="Knife", meta=(ClampMin=0.01, Units="s"))
	float StrikeTime = 0.09f;

	UPROPERTY(EditAnywhere, Category="Knife", meta=(ClampMin=0.01, Units="s"))
	float RecoverTime = 0.26f;

	/** Hit-stop: both bodies run at HitStopDilation for HitStopTime (s, ~3 frames at 60 fps). */
	UPROPERTY(EditAnywhere, Category="Knife", meta=(ClampMin=0, Units="s"))
	float HitStopTime = 0.055f;

	UPROPERTY(EditAnywhere, Category="Knife", meta=(ClampMin=0.01, ClampMax=1))
	float HitStopDilation = 0.05f;

	/** View jolt on a flesh hit and on a wall hit (degrees). */
	UPROPERTY(EditAnywhere, Category="Knife")
	FRotator FleshPunch = FRotator(-1.4, 0.8, 0.0);

	UPROPERTY(EditAnywhere, Category="Knife")
	FRotator WallPunch = FRotator(-0.6, 0.3, 0.0);

	/** Takedown reach (cm, eye to body) and the cone behind the victim that counts as "from behind" (degrees off his back). */
	UPROPERTY(EditAnywhere, Category="Takedown", meta=(ClampMin=50, Units="cm"))
	float TakedownRange = 170.0f;

	UPROPERTY(EditAnywhere, Category="Takedown", meta=(ClampMin=0, ClampMax=90, Units="deg"))
	float BehindHalfAngle = 65.0f;

	/** Whole takedown (s): input is locked meanwhile. */
	UPROPERTY(EditAnywhere, Category="Takedown", meta=(ClampMin=0.3, Units="s"))
	float TakedownDuration = 1.15f;

	/** Victim is pulled to this distance in front of the player (cm, capsule to capsule), over TakedownAlignTime (s). Closer puts the camera in his hair. */
	UPROPERTY(EditAnywhere, Category="Takedown", meta=(ClampMin=20, Units="cm"))
	float TakedownDistance = 95.0f;

	/** Height above the victim's capsule centre the view settles on during the takedown (cm): the upper back, so the view tilts down. */
	UPROPERTY(EditAnywhere, Category="Takedown", meta=(Units="cm"))
	float TakedownLookHeight = 18.0f;

	UPROPERTY(EditAnywhere, Category="Takedown", meta=(ClampMin=0.01, Units="s"))
	float TakedownAlignTime = 0.15f;

	/** Bone the takedown stab lands on (upper back / chest; a torso kill, not a headshot). */
	UPROPERTY(EditAnywhere, Category="Takedown")
	FName TakedownBone = FName("spine_04");

	/** Blood, wound decals and flesh impact sound (DA_KochImpactEffects). */
	UPROPERTY(EditAnywhere, Category="Effects")
	TObjectPtr<UKochImpactEffectSet> ImpactEffects;

	UPROPERTY(EditAnywhere, Category="Effects")
	TObjectPtr<USoundBase> SwingSound;

	/** Blade in flesh, on top of the impact set's flesh sound. */
	UPROPERTY(EditAnywhere, Category="Effects")
	TObjectPtr<USoundBase> FleshSound;

	UPROPERTY(EditAnywhere, Category="Effects")
	TObjectPtr<USoundBase> WallSound;

private:

	enum class EPhase : uint8
	{
		Idle,
		Windup,
		Strike,
		Recover,
		Takedown
	};

	/** Starts a takedown if an enemy in reach qualifies. */
	bool TryTakedown();

	void StartAttack();

	/** Sweep and hit for the current attack. */
	void Strike();

	void UpdateTakedown(float DeltaSeconds);

	/** One takedown stab; the first kills. */
	void TakedownStab(bool bLethal);

	/** Damage, blood, sound, jolt and hit-stop for a blade hit on a body. */
	void HitBody(const FHitResult& Hit, const FVector& Direction, float Damage, TSubclassOf<UDamageType> DamageType);

	void StartHitStop(AActor* Victim);
	void EndHitStop();

	void EndTakedown();

	EPhase Phase = EPhase::Idle;
	float PhaseTime = 0.0f;
	bool bSlash = false;
	bool bQueued = false;

	TWeakObjectPtr<AShooterNPC> TakedownVictim;
	FVector VictimStartLocation = FVector::ZeroVector;
	FQuat VictimStartRotation = FQuat::Identity;
	FVector VictimTargetLocation = FVector::ZeroVector;
	FQuat VictimTargetRotation = FQuat::Identity;
	int32 TakedownStabs = 0;

	TWeakObjectPtr<AActor> HitStopVictim;
	FTimerHandle HitStopTimer;
};
