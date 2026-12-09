// Bullet impact effects: a data asset mapping surface -> particles/decal/sound, and the world subsystem that plays them and caps decals.
// Used by UKochBallisticsSubsystem (hits) and UKochHitReactionComponent (blood pool). Idea from Lyra's context effects (Epic sample), without GAS.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "Combat/KochCombatTypes.h"
#include "KochImpactEffects.generated.h"

class UDecalComponent;
class UMaterialInterface;
class UNiagaraSystem;
class UPrimitiveComponent;
class USoundBase;
struct FHitResult;

/** What one hit on one kind of surface looks and sounds like. Every field is optional. */
USTRUCT(BlueprintType)
struct FKochImpactEffect
{
	GENERATED_BODY()

	/** Spawned at the hit, X axis along the surface normal (dust puff, sparks, dirt kick, flesh spray). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact")
	TObjectPtr<UNiagaraSystem> Particles;

	/** Second burst with the same frame: heavy, fast, falling bits (concrete chips, splinters, glass shards). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact")
	TObjectPtr<UNiagaraSystem> Debris;

	/** Particles leave between the normal and the ricochet direction (sparks off metal) instead of along the normal. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact")
	bool bAlongRicochet = false;

	/** Bullet hole or wound, projected into the surface. One is picked at random per hit. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact")
	TArray<TObjectPtr<UMaterialInterface>> Decals;

	/** Decal radius, random between X and Y (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact")
	FVector2D DecalRadius = FVector2D(4.0, 7.0);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact")
	TObjectPtr<USoundBase> Sound;
};

UCLASS(BlueprintType)
class KOCHSIMULATOR_API UKochImpactEffectSet : public UDataAsset
{
	GENERATED_BODY()

public:

	/** Used for any surface missing from Surfaces. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact")
	FKochImpactEffect Default;

	/** Flesh is every pawn; the other surfaces come from UKochPhysicalMaterial. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact")
	TMap<EKochSurface, FKochImpactEffect> Surfaces;

	/** Blood thrown onto whatever is behind a flesh hit, within BloodSplatterDistance. One is picked at random. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Blood")
	TArray<TObjectPtr<UMaterialInterface>> BloodSplatterDecals;

	/** Radius, random between X and Y (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Blood")
	FVector2D BloodSplatterRadius = FVector2D(18.0, 40.0);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Blood", meta=(ClampMin=0, Units="cm"))
	float BloodSplatterDistance = 250.0f;

	/** Pool that fades in under a corpse, one picked at random. The material needs a Decal Lifetime Opacity node for the fade. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Blood")
	TArray<TObjectPtr<UMaterialInterface>> BloodPoolDecals;

	/** Radius, random between X and Y (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Blood")
	FVector2D BloodPoolRadius = FVector2D(45.0, 70.0);

	/** Seconds the pool takes to appear. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Blood", meta=(ClampMin=0, Units="s"))
	float BloodPoolFadeIn = 6.0f;

	/** Seconds the pool keeps spreading to full size (fast at first, then slower, like a real pool). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Blood", meta=(ClampMin=0.1, Units="s"))
	float BloodPoolSpreadTime = 14.0f;

	/** Size at the start of the spread, as a share of the final radius. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Blood", meta=(ClampMin=0.05, ClampMax=1))
	float BloodPoolStartScale = 0.2f;

	const FKochImpactEffect& FindEffect(EKochSurface Surface) const;
};

/** Plays and caps impact effects for the whole world: decal rings, a Niagara budget, spreading blood pools. */
UCLASS()
class KOCHSIMULATOR_API UKochImpactSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:

	/** Particles, sound and decal for one hit; on flesh also the blood splatter behind the victim (the exit mist is the victim's, UKochHitReactionComponent). ShotDirection is the bullet's travel direction. */
	void PlayImpact(const UKochImpactEffectSet& Effects, const FHitResult& Hit, const FVector& ShotDirection, EKochSurface Surface, float GoreScale = 1.0f);

	/** Wound decal (the set's Flesh decals) on a body, attached to Bone; RadiusScale > 1 for exit wounds. */
	void SpawnWound(const UKochImpactEffectSet& Effects, UPrimitiveComponent* Body, FName Bone, const FVector& Location, const FVector& Normal, float RadiusScale);

	/** Small drop of blood on the floor under Location (a crawl trail). Uses the pool decals, shrunk, in the general decal ring. */
	void SpawnBloodDrip(const UKochImpactEffectSet& Effects, const FVector& Location, const AActor* IgnoredActor, float Radius);

	/**
	 * What a non-pawn hit struck: the UKochPhysicalMaterial if it has one, else guessed once per render material from its name
	 * (MI_Steel_* = metal, MI_Glass = glass, MI_Ground_Dirt = dirt, ...); landscape counts as dirt. Needs bReturnFaceIndex on
	 * complex traces to find the material of the face that was hit.
	 */
	EKochSurface ResolveSurface(const FHitResult& Hit);

	/** Counts for koch.CombatStats: live decals, live pools, Niagara starts in the last FXSlotTime. */
	void GetStats(int32& OutDecals, int32& OutPools, int32& OutRecentFX) const;

	/** Blood pool on the ground under Location (searches 150 cm down) that spreads over BloodPoolSpreadTime. IgnoredActor: the corpse. */
	void SpawnBloodPool(const UKochImpactEffectSet& Effects, const FVector& Location, const AActor* IgnoredActor);

	/**
	 * Spawns a pooled one-shot Niagara system unless MaxFX systems started within the last FXSlotTime seconds.
	 * bForce skips the budget (player feedback that must show, e.g. the spray). Returns false when skipped.
	 */
	bool SpawnFX(UNiagaraSystem* System, const FVector& Location, const FRotator& Rotation, bool bForce = false);

protected:

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Deinitialize() override;

private:

	/** Projects a decal into a surface; attached when the surface can move (bone, prop). Returns null if it could not be created. */
	UDecalComponent* SpawnDecal(UMaterialInterface* Material, float Radius, UPrimitiveComponent* OnComponent, FName BoneName, const FVector& Location, const FVector& Normal,
		TArray<TWeakObjectPtr<UDecalComponent>>& Ring, int32& NextIndex, int32 MaxCount);

	/** Grows the spreading pools; runs on a timer only while one is spreading. */
	void UpdatePools();

	struct FSpreadingPool
	{
		TWeakObjectPtr<UDecalComponent> Decal;
		double StartTime = 0.0;
		float Duration = 1.0f;
		float StartScale = 0.2f;
	};

	/** Ring of live bullet holes, wounds and splatters; weak because attached ones die with their owner. */
	TArray<TWeakObjectPtr<UDecalComponent>> Decals;
	int32 NextDecal = 0;

	/** Pools have their own ring so gunfire never recycles them. */
	TArray<TWeakObjectPtr<UDecalComponent>> Pools;
	int32 NextPool = 0;

	TArray<FSpreadingPool> Spreading;

	/** Surface per render material, guessed from its name once. */
	TMap<TObjectKey<UMaterialInterface>, EKochSurface> SurfaceCache;
	FTimerHandle SpreadTimer;

	/** Start times of the last MaxFX systems (ring). */
	TArray<double> FXStartTimes;
	int32 NextFX = 0;

	/** Oldest decal is destroyed past this count. DBuffer cost follows on-screen overlap, so the cap is about memory and clutter. */
	static constexpr int32 MaxDecals = 128;

	static constexpr int32 MaxPools = 24;

	/** Niagara budget: at most MaxFX one-shot systems started per FXSlotTime (s); our impact systems live under a second.
	 *  40/s covers a 10 rounds/s rifle with two bursts per impact, plus blood. */
	static constexpr int32 MaxFX = 40;
	static constexpr double FXSlotTime = 1.0;

	/** Pool spread update rate (s): 10 Hz is smooth for a slow spread. */
	static constexpr float SpreadInterval = 0.1f;

	/** Half-depth of the projection box (cm): thin, so decals do not wrap around corners. */
	static constexpr float DecalDepth = 6.0f;
};
