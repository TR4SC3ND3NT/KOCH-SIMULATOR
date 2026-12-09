// Combat knife (slot Melee): LMB stabs and slashes in turn with a short reach sweep, hit-stop on both bodies, a view jolt,
// flesh sound and blood; the blade itself gets bloody and dries. On an unaware, blinded, staggered, surrendered or turned-away
// enemy it is a takedown (instant kill), in one of three variants: a stab in the back, a gut stab from the front, or pinned
// against the wall behind him. The victim is pulled into place in code (no Motion Warping: no paired clips to warp yet).
// Procedural first-person motion (no arm clip yet). Used by the inventory (agent 2) and koch.Equip.

#pragma once

#include "CoreMinimal.h"
#include "Combat/KochHandItem.h"
#include "KochKnife.generated.h"

class AShooterNPC;

/** What the melee key would do to the man in front: nothing, a stealth takedown (behind / unaware) or a finisher (reeling). */
enum class EKochTakedownKind : uint8
{
	None,
	Takedown,
	Finish
};
class UKochImpactEffectSet;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USoundBase;
struct FHitResult;

UCLASS()
class KOCHSIMULATOR_API AKochKnife : public AKochHandItem
{
	GENERATED_BODY()

public:

	AKochKnife();

	/** Takedown or finisher available on what Viewer looks at (for the "[F] Finish" prompt; no side effects). */
	EKochTakedownKind PeekTakedown(const ACharacter& Viewer) const;

	/** True while a swing or a takedown is playing. */
	bool IsBusy() const { return Phase != EPhase::Idle; }

	/** True while a takedown is playing (input is locked). */
	bool IsInTakedown() const { return Phase == EPhase::Takedown; }

	//~Begin IKochEquippable
	virtual void StartPrimaryUse() override;
	virtual void OnEquipped(ACharacter* NewHolder) override;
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

	/** Bone the takedown stab lands on (upper back / chest; a torso kill, not a headshot), and the belly for the gut stab. */
	UPROPERTY(EditAnywhere, Category="Takedown")
	FName TakedownBone = FName("spine_04");

	UPROPERTY(EditAnywhere, Category="Takedown")
	FName GutBone = FName("spine_02");

	/** A wall this close behind a facing victim (cm) turns the takedown into a pin against it. */
	UPROPERTY(EditAnywhere, Category="Takedown", meta=(ClampMin=0, Units="cm"))
	float WallPinReach = 110.0f;

	/** Gut stab: victim pulled to this distance (cm, capsule to capsule); closer than the back stab, he is bent over the blade. */
	UPROPERTY(EditAnywhere, Category="Takedown", meta=(ClampMin=20, Units="cm"))
	float FrontTakedownDistance = 80.0f;

	/** Blade material with scalar Blood (0..1, coverage from the tip) and Wetness (1 fresh .. 0 dry). Default: Items/M_KochKnifeBlade. */
	UPROPERTY(EditAnywhere, Category="Effects")
	TSoftObjectPtr<UMaterialInterface> BladeMaterial;

	/** Blood each flesh hit adds to the blade, and seconds until it is dry. */
	UPROPERTY(EditAnywhere, Category="Effects", meta=(ClampMin=0, ClampMax=1))
	float BloodPerHit = 0.4f;

	UPROPERTY(EditAnywhere, Category="Effects", meta=(ClampMin=1, Units="s"))
	float BloodDryTime = 45.0f;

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

	enum class ETakedownStyle : uint8
	{
		BackStab,
		FrontGut,
		WallPin
	};

	/** Swaps the steel slots of the view mesh for the bloody-blade material (once). */
	void SetupBlade();

	/** Blood on the blade after a flesh hit. */
	void BloodyBlade();

	/** Starts a takedown if an enemy in reach qualifies. */
	bool TryTakedown();

	/** The enemy in reach and what can be done to him (shared by TryTakedown and PeekTakedown). */
	EKochTakedownKind FindTakedown(const ACharacter& Viewer, const FVector& Eye, const FRotator& View, AShooterNPC*& OutVictim, bool& bOutBehind) const;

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
	ETakedownStyle Style = ETakedownStyle::BackStab;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BladeMID;

	float BladeBlood = 0.0f;
	float BladeUpdateTime = 0.0f;
	double LastBloodTime = 0.0;

	TWeakObjectPtr<AActor> HitStopVictim;
	FTimerHandle HitStopTimer;
};
