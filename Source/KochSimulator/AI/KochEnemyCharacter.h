// Hostile NPC for the KOCH squad: Pac-Man role, per-difficulty tuning, CS-style "accurate only when nearly stopped" aim.
// Thin BP children (BP_Enemy_Guard/Interceptor/Flanker/Heavy/Donk) set mesh, weapon, GhostRole, Tuning and BodyScale.

#pragma once

#include "CoreMinimal.h"
#include "ShooterNPC.h"
#include "KochEnemyTypes.h"
#include "KochEnemyCharacter.generated.h"

class UKochAwarenessComponent;
class UAnimMontage;
class USoundBase;
class AKochEnemyCharacter;

/** Every damaging hit and the killing one (Damage, instigator, causer); the gate encounter tells a gun from a knife by the causer. */
DECLARE_MULTICAST_DELEGATE_FourParams(FKochEnemyDamaged, AKochEnemyCharacter* /*Enemy*/, float /*Damage*/, AController* /*Instigator*/, AActor* /*Causer*/);

UCLASS(abstract)
class KOCHSIMULATOR_API AKochEnemyCharacter : public AShooterNPC
{
	GENERATED_BODY()

public:
	AKochEnemyCharacter();

	EKochGhostRole GetRole() const { return GhostRole; }
	const FKochEnemyTuning& GetActiveTuning() const { return ActiveTuning; }
	FVector GetAnchorLocation() const { return AnchorLocation; }
	bool IsAlive() const { return !bIsDead; }
	bool IsElroy() const { return bElroy; }
	UKochAwarenessComponent* GetAwareness() const { return Awareness; }
	const FText& GetDisplayName() const { return DisplayName; }
	void SetDisplayName(const FText& Name) { DisplayName = Name; }

	/** After spawning: a named boss with HealthScale times his tuned health on every difficulty (AKochEncounter). */
	void MakeBoss(const FText& Name, float HealthScale);

	/** Multiplies his tuned health on every difficulty and refills it (zombie kinds). */
	void ScaleHealth(float Scale);

	/** Health left, 0..1. */
	float GetHealthShare() const;

	/** Fights as a marksman (Donk): keeps his gun and tactics as a zombie. */
	bool IsMarksman() const { return bAimAtHead; }
	USkeletalMeshComponent* GetFaceMesh() const { return FaceMesh; }
	USoundBase* GetHeadshotKillSound() const { return HeadshotKillSound; }
	float GetBurstDuration() const { return BurstDuration; }

	/** Temporary speed multiplier (StateTree: walk while suspicious/searching = quiet). 1 = run. */
	void SetMoveSpeedScale(float Scale);

	/** Speed cap while Unaware (patrols and posted guards walk); 0 = no cap. Units: cm/s. */
	void SetCalmWalkSpeed(float Speed);

	/** Actor tag that marks a blinded character (pepper spray). Blinded enemies see nothing and do not shoot. */
	static const FName BlindedTag;

	/** True while the actor tag "Koch.State.Blinded" or the gameplay tag Koch.State.Blinded (IGameplayTagAssetInterface) is present. */
	bool IsBlinded() const;

	/** Adds BlindedTag and removes it after Seconds (<= 0: until ClearBlinded). For tools without their own state. */
	void SetBlinded(float Seconds);
	void ClearBlinded();

	/** Lets go of the gun (out of the fight for good): it falls with physics if it has a physics asset, else it is hidden. */
	void DropWeapon();

	/** Multiplies BodyScale before BeginPlay (population variety: a few percent taller or shorter). */
	void SetBodyScaleMultiplier(float Multiplier) { BodyScale *= FMath::Clamp(Multiplier, 0.8f, 1.2f); }

	/** Cheaper animation for crowds: update-rate optimisation and montage-only ticking when off screen. */
	void ApplyCrowdOptimizations();

	FKochEnemyDamaged OnEnemyDamaged;

	/** Forwards to AShooterNPC (zones, reactions, death) and broadcasts OnEnemyDamaged for encounters. */
	virtual float TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/**
	 * Turns this enemy into unarmed KOCH staff: the weapon is removed, he walks at WalkSpeed with the unarmed
	 * locomotion blend space (idle to walk to run by speed) instead of the rifle animation graph.
	 */
	void SetStaffMode(class UBlendSpace* Locomotion, float WalkSpeed);

	/** Called by UKochSquadSubsystem when only a few enemies are left (Pac-Man "Cruise Elroy"). */
	void SetElroy(bool bNewElroy);

	/** Overrides the Regroup point (default: spawn location). */
	UFUNCTION(BlueprintCallable, Category = "Koch|Squad")
	void SetAnchorLocation(const FVector& NewAnchor) { AnchorLocation = NewAnchor; }

	//~Begin IShooterWeaponHolder
	/** Widens the aim cone with move speed above AccurateSpeedRatio, narrows it while crouched. */
	virtual FVector GetWeaponTargetLocation() override;

	/** Like the template, but falls back to WeaponFallbackBone when the body lacks the grip socket (MetaHuman bodies). */
	virtual void AttachWeaponMeshes(AShooterWeapon* WeaponToAttach) override;

	/** The weapon calls this per shot and at reload start; plays FireMontage or ReloadMontage on the body. */
	virtual void PlayFiringMontage(UAnimMontage* Montage) override;
	//~End IShooterWeaponHolder

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void UnPossessed() override;

	/** Plays a footstep when the stride is covered; silent when walking or crouched (CS rule). Timer, not Tick. */
	void UpdateFootsteps();

	UFUNCTION()
	void HandleDifficultyChanged(EKochDifficulty NewDifficulty);

	void ApplyTuning(EKochDifficulty Difficulty);
	void ApplyMoveSpeed();

	/** Trigger time of one "Koch Shoot Burst" (s); weapon-specific (pistol taps, LMG long bursts). 0 = the task's value. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Combat", meta = (ClampMin = 0, Units = "s"))
	float BurstDuration = 0.0f;

	/** Aims each shot at the head or the body by HeadAimChance (Donk). Pair with a hitscan weapon. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Combat")
	bool bAimAtHead = false;

	/** Share of shots aimed at the head per difficulty; the others aim at the body and cannot hit the head. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Combat", meta = (EditCondition = "bAimAtHead"))
	TMap<EKochDifficulty, float> HeadAimChance;

	/** Multiplies the aim cone while aiming at the head, so the tuned cones stay meaningful on a small target. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Combat", meta = (ClampMin = 0, ClampMax = 1, EditCondition = "bAimAtHead"))
	float HeadAimConeScale = 0.25f;

	/** Name in the kill feed (e.g. "Donk"). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|UI")
	FText DisplayName = NSLOCTEXT("KochEnemy", "DefaultName", "Enemy");

	/** Pac-Man role that decides where this enemy moves. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Squad")
	EKochGhostRole GhostRole = EKochGhostRole::Chaser;

	/** Tuning per difficulty; missing entries fall back to FKochEnemyTuning defaults. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Tuning")
	TMap<EKochDifficulty, FKochEnemyTuning> Tuning;

	/** Uniform actor scale (Donk: built at 160 cm, 0.75 -> 120 cm). Capsule scales with it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Body", meta = (ClampMin = 0.5, ClampMax = 1.5))
	float BodyScale = 1.0f;

	/** Bone used when the body mesh has no ThirdPersonWeaponSocket (MetaHuman skeletons ship without HandGrip_R). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Body")
	FName WeaponFallbackBone = FName("hand_r");

	/** Grip offset relative to WeaponFallbackBone; default = UE5 Manny's HandGrip_R socket (cm, degrees). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Body")
	FTransform WeaponFallbackOffset = FTransform(FRotator(0.0, 90.0, 0.0), FVector(-7.01, 2.05, 0.0));

	/** Extra speed while Elroy is active (0.1 = +10 %). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Squad", meta = (ClampMin = 0, ClampMax = 1))
	float ElroySpeedBonus = 0.1f;

	/** MetaHuman face: follows the body (leader pose). Grooms (hair, brows) attach to it in the BP. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Body")
	TObjectPtr<USkeletalMeshComponent> FaceMesh;

	/** MetaHuman outfit: follows the body (leader pose). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Body")
	TObjectPtr<USkeletalMeshComponent> OutfitMesh;

	/** Third-person shot kick, additive (Lyra AM_MM_Rifle_Fire, slot FullBodyAdditivePreAim). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Animation")
	TObjectPtr<UAnimMontage> FireMontage;

	/** Third-person reload (Lyra AM_MM_Rifle_Reload, slot UpperBody; carries the mag sounds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Animation")
	TObjectPtr<UAnimMontage> ReloadMontage;

	/** Played in 2D when this enemy kills with a headshot (Donk); empty = silent. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Sound")
	TObjectPtr<USoundBase> HeadshotKillSound;

	/** Footstep sounds, picked at random (attenuation comes from the sound asset). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Sound")
	TArray<TObjectPtr<USoundBase>> FootstepSounds;

	/** Distance per footstep at BodyScale 1 (a jog stride is ~1.5 m); scaled by BodyScale. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Sound", meta = (ClampMin = 20, Units = "cm"))
	float FootstepStride = 150.0f;

	/** Steps are full volume only above this fraction of RunSpeed (CS: shift-walk is silent to the AI). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Sound", meta = (ClampMin = 0, ClampMax = 1))
	float FootstepSpeedRatio = 0.6f;

	/** Volume of walking steps (patrols): the player hears them coming before he sees them. 0 = silent walk. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Sound", meta = (ClampMin = 0, ClampMax = 1))
	float WalkFootstepVolume = 0.55f;

	/** Below this speed no steps at all (shuffling on the spot). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Sound", meta = (ClampMin = 0, Units = "cm/s"))
	float MinFootstepSpeed = 70.0f;

	/** Senses, memory and awareness state (Unaware/Suspicious/Hunt/Engage/Search). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Awareness")
	TObjectPtr<UKochAwarenessComponent> Awareness;

	/** First shots of an engagement that deliberately miss close (whip past the player's head). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Combat|Fairness", meta = (ClampMin = 0))
	int32 WarningShots = 2;

	/** Aim cone multiplier at the start of an engagement, easing to 1 over AimSettleTime: aim gets better the longer he is on you. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Combat|Fairness", meta = (ClampMin = 1))
	float FirstAimConeScale = 3.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Combat|Fairness", meta = (ClampMin = 0.1, Units = "s"))
	float AimSettleTime = 2.5f;

	/** Extra aim cone (degrees) per 100 cm/s of the target's speed: a running or sprinting player is hard to hit. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Combat|Fairness", meta = (ClampMin = 0))
	float TargetSpeedCone = 0.9f;

private:
	void UpdateStaffAnimation();
	/** Cone scale and warning shots for the current engagement (see Fairness). */
	float GetEngagementConeScale() const;
	int32 ShotsThisEngagement = 0;
	double EngageStartTime = 0.0;
	void HandleAwarenessStateChanged(UKochAwarenessComponent* Source, EKochAwareness OldState, EKochAwareness NewState);

	FTimerHandle BlindTimer;
	float CalmWalkSpeed = 0.0f;

	UPROPERTY(Transient)
	TObjectPtr<UBlendSpace> StaffLocomotion;
	FTimerHandle StaffAnimTimer;

	FKochEnemyTuning ActiveTuning;
	float MoveSpeedScale = 1.0f;
	FVector AnchorLocation = FVector::ZeroVector;
	bool bElroy = false;
	bool bTuningApplied = false;
	FTimerHandle FootstepTimer;
	float FootstepDistance = 0.0f;
};
