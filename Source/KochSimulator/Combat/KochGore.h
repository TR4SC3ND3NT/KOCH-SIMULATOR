// Dismemberment and gore (R3). Enemies lose limbs and heads once a part has taken enough damage (a close shotgun blast at once,
// rifle rounds after a few hits, a blade faster), bellies spill guts, and every cut throws blood, meat and bone; shooting a body
// keeps making a mess. Sons of the Forest's dismemberment as the reference, pushed further.
//   UKochGoreComponent (on AShooterNPC): damage per part, severing, stump spurts.
//   AKochSeveredPart: the piece that comes off, flying on its own physics.
//   UKochGoreSubsystem: the shared content (Content/KochSimulator/Combat/Gore, Scripts/Unreal/Combat/setup_gore.py) and the caps.
// Method: the body hides the cut branch (USkinnedMeshComponent::HideBoneByName collapses it onto the parent joint and removes its
// physics bodies; clothes that follow the body go with it). The piece is a UPoseableMeshComponent copy of the body (and of those
// clothes) frozen in the pose of the moment, with every bone outside the branch collapsed onto the cut, riding a simulated capsule.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "Combat/KochCombatTypes.h"
#include "KochGore.generated.h"

class UCapsuleComponent;
class UMaterialInterface;
class UNiagaraSystem;
class UPoseableMeshComponent;
class USkeletalMeshComponent;
class USkinnedMeshComponent;
class USoundBase;
class UStaticMesh;
class UStaticMeshComponent;

/** What can come off a body (Belly: it opens and the guts spill). */
UENUM()
enum class EKochGorePart : uint8
{
	None,
	Head,
	UpperArmL,
	LowerArmL,
	UpperArmR,
	LowerArmR,
	ThighL,
	CalfL,
	ThighR,
	CalfR,
	Belly,
	Count UMETA(Hidden)
};

/** Shared gore content, loaded when the world starts, and the world-wide caps on gibs and severed pieces. */
UCLASS()
class KOCHSIMULATOR_API UKochGoreSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:

	bool IsReady() const { return bLoaded; }

	/** A gib thrown from Location at Velocity (cm/s), tumbling; past MaxGibs the oldest goes. */
	void SpawnGib(UStaticMesh* Mesh, UMaterialInterface* Material, const FVector& Location, const FVector& Velocity, float Scale);

	/** A severed piece in the world; past MaxPieces the oldest one nobody sees goes. */
	void AddPiece(AActor* Piece);

	/** Live counts for koch.CombatStats. */
	int32 GetNumGibs() const;
	int32 GetNumPieces() const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> Chunks;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> BoneShards;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> GutsCoil;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> GutsStrand;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> Stump;

	/** Brain matter: the chunk meshes in a paler material. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Brain;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> BloodSpray;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> BloodBurst;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> BloodSpurt;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> TearSound;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> SplatSound;

	/** Gibs in the world at most (each a simulated static mesh; asleep once still). */
	static constexpr int32 MaxGibs = 64;

	/** Severed pieces at most (each a posed skinned mesh and its clothes). */
	static constexpr int32 MaxPieces = 16;

protected:

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:

	UPROPERTY(Transient)
	TObjectPtr<AActor> GibOwner;

	/** Oldest first; a ring once full. */
	TArray<TWeakObjectPtr<UStaticMeshComponent>> Gibs;
	int32 NextGib = 0;

	TArray<TWeakObjectPtr<AActor>> Pieces;

	bool bLoaded = false;
};

/** Counts damage per body part and takes parts off. Lives on AShooterNPC; works on any character whose body has the UE5 mannequin bone names. */
UCLASS(ClassGroup=(Koch), meta=(BlueprintSpawnableComponent))
class KOCHSIMULATOR_API UKochGoreComponent : public UActorComponent
{
	GENERATED_BODY()

public:

	UKochGoreComponent();

	/**
	 * Counts the hit against its part (the larger of its damage and the round's, times closeness; blades BladeFactor times more).
	 * Returns the part that has now taken enough to come off, else None. On a belly already open every hit throws more of it.
	 */
	EKochGorePart AddHit(const FKochDamageInfo& Info);

	/** Takes Part off the body (call once the body ragdolls): the piece flies, blood, meat and bone; Belly spills the guts. */
	void Sever(EKochGorePart Part, const FKochDamageInfo& Info);

	bool IsSevered(EKochGorePart Part) const { return bSevered[static_cast<int32>(Part)]; }

protected:

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Gore damage each part takes before it comes off (an AK round at 5 m: ~70 on the body or a limb, ~290 on the head; a pellet ~20). */
	UPROPERTY(EditAnywhere, Category="Gore", meta=(ClampMin=1))
	float HeadThreshold = 180.0f;

	UPROPERTY(EditAnywhere, Category="Gore", meta=(ClampMin=1))
	float UpperArmThreshold = 110.0f;

	UPROPERTY(EditAnywhere, Category="Gore", meta=(ClampMin=1))
	float LowerArmThreshold = 70.0f;

	UPROPERTY(EditAnywhere, Category="Gore", meta=(ClampMin=1))
	float ThighThreshold = 170.0f;

	UPROPERTY(EditAnywhere, Category="Gore", meta=(ClampMin=1))
	float CalfThreshold = 95.0f;

	UPROPERTY(EditAnywhere, Category="Gore", meta=(ClampMin=1))
	float BellyThreshold = 160.0f;

	/** A blade cuts: its damage counts this many times. */
	UPROPERTY(EditAnywhere, Category="Gore", meta=(ClampMin=1))
	float BladeFactor = 1.6f;

	/** Speed the piece leaves with, on top of the body part's own (cm/s), times the hit's gore scale. */
	UPROPERTY(EditAnywhere, Category="Gore", meta=(ClampMin=0, Units="cm/s"))
	float PiecePush = 150.0f;

	/** Pulses of blood from a fresh stump, and seconds between them (a heart still beating, then not). */
	UPROPERTY(EditAnywhere, Category="Gore", meta=(ClampMin=0))
	int32 SpurtCount = 6;

	UPROPERTY(EditAnywhere, Category="Gore", meta=(ClampMin=0.05, Units="s"))
	float SpurtInterval = 0.38f;

private:

	struct FPartDef
	{
		const TCHAR* CutBone;
		const TCHAR* EndBone;
		float Extension;  // the piece's capsule goes this far past EndBone (cm): a hand, a foot, the skull
		float Radius;     // cm
		float Mass;       // kg
	};

	static const FPartDef& GetDef(EKochGorePart Part);
	float GetThreshold(EKochGorePart Part) const;

	/** The part a hit on Bone counts against (the nearest cut bone up the chain; the lower spine and pelvis are the belly). */
	EKochGorePart FindPart(FName Bone) const;

	/** Hides the branch on the body and everything that shows it (clothes, a face mesh, hair). */
	void HideBranch(FName CutBone, bool bHead);

	/** A stump cap on Parent at Location, facing Outward, sized to Radius (cm). */
	UStaticMeshComponent* AddStump(USceneComponent* Parent, FName Socket, const FVector& Location, const FVector& Outward, float Radius) const;

	void SpillGuts(const FKochDamageInfo& Info);
	void ThrowGibs(const FVector& At, const FVector& Direction, int32 Meat, int32 Bones, bool bBrain, float Speed) const;
	void Splash(const FVector& At, const FVector& Direction) const;
	void Pump();

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Body;

	float Damage[static_cast<int32>(EKochGorePart::Count)] = {};
	bool bSevered[static_cast<int32>(EKochGorePart::Count)] = {};

	/** Stumps still pumping. */
	struct FSpurt
	{
		TWeakObjectPtr<USceneComponent> Stump;
		int32 Left = 0;
	};
	TArray<FSpurt, TInlineAllocator<4>> Spurts;
	FTimerHandle SpurtTimer;

	/** Gibs thrown from an open belly by later hits (the mess has an end). */
	int32 BellyMess = 0;
	static constexpr int32 MaxBellyMess = 12;
};

/** A severed limb or head: the body's branch, posed and dressed as it was, tumbling on a capsule. Made by UKochGoreComponent. */
UCLASS(NotBlueprintable)
class KOCHSIMULATOR_API AKochSeveredPart : public AActor
{
	GENERATED_BODY()

public:

	AKochSeveredPart();

	/**
	 * Copies Body's branch under CutBone as it is now (and the same branch of Dressing: clothes, a face), on a capsule from the cut to
	 * EndBone (+ Extension), leaving at Velocity. Returns false (and the actor should be destroyed) when the body cannot be copied.
	 */
	bool Build(USkeletalMeshComponent& Body, TConstArrayView<USkinnedMeshComponent*> Dressing, FName CutBone, FName EndBone, float Extension,
		float Radius, float Mass, const FVector& Velocity);

	UPoseableMeshComponent* GetPose() const { return Pose; }

private:

	UPROPERTY(VisibleAnywhere, Category="Gore")
	TObjectPtr<UCapsuleComponent> Capsule;

	UPROPERTY(Transient)
	TObjectPtr<UPoseableMeshComponent> Pose;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USkinnedMeshComponent>> Dress;
};
