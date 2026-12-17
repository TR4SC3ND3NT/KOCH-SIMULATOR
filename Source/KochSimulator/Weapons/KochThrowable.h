// Thrown frag grenade or flashbang: a small physics body that bounces, then goes off after its fuse. Spawned by
// UKochInventoryComponent::Throw (keys G / F). Frag: radial damage with line-of-sight falloff, physics impulse, camera
// shake, alarm. Flashbang: blinds enemies who can see it (UKochStatusComponent, longer when facing it) and whites out
// the player's view if they look at it. Everything happens once at detonation; no tick.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Shakes/DefaultCameraShakeBase.h"
#include "KochThrowable.generated.h"

class UNiagaraSystem;
class UPointLightComponent;
class USoundBase;
class UStaticMeshComponent;
class UMaterialInterface;

UENUM(BlueprintType)
enum class EKochThrowableKind : uint8
{
	Frag,
	Flashbang
};

/** Blast shake felt near a detonation (scaled down with distance by the world shake). */
UCLASS()
class KOCHSIMULATOR_API UKochBlastCameraShake : public UDefaultCameraShakeBase
{
	GENERATED_BODY()

public:

	UKochBlastCameraShake(const FObjectInitializer& ObjectInitializer);
};

UCLASS()
class KOCHSIMULATOR_API AKochThrowable : public AActor
{
	GENERATED_BODY()

public:

	/** Before FinishSpawning: goes off this soon (the bomber zombie uses a frag as his blast). */
	void SetFuse(float Seconds) { FuseTime = Seconds; }

	AKochThrowable();

	/** Starts the flight: velocity (cm/s) and spin. Called right after spawning. */
	void Launch(const FVector& Velocity);

	/** The thrown model (its class default is the one shown in the throwing hand). */
	UStaticMeshComponent* GetMesh() const { return Mesh; }

	EKochThrowableKind GetKind() const { return Kind; }

protected:

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, Category="Components")
	TObjectPtr<UStaticMeshComponent> Mesh;

	/** The flash of the detonation (a few frames). */
	UPROPERTY(VisibleAnywhere, Category="Components")
	TObjectPtr<UPointLightComponent> BlastLight;

	UPROPERTY(EditAnywhere, Category="Throwable")
	EKochThrowableKind Kind = EKochThrowableKind::Frag;

	/** Seconds from the throw to the detonation. */
	UPROPERTY(EditAnywhere, Category="Throwable", meta=(ClampMin=0.2, ClampMax=10, Units="s"))
	float FuseTime = 3.5f;

	/** Frag: full damage inside InnerRadius, falling to MinDamage at OuterRadius; walls stop it (visibility trace). */
	UPROPERTY(EditAnywhere, Category="Frag")
	float Damage = 220.0f;

	UPROPERTY(EditAnywhere, Category="Frag")
	float MinDamage = 15.0f;

	UPROPERTY(EditAnywhere, Category="Frag", meta=(Units="cm"))
	float InnerRadius = 300.0f;

	UPROPERTY(EditAnywhere, Category="Frag", meta=(Units="cm"))
	float OuterRadius = 900.0f;

	/** Velocity change (cm/s) given to loose physics bodies (corpses, props, cases) at the centre. */
	UPROPERTY(EditAnywhere, Category="Frag", meta=(Units="cm/s"))
	float BlastImpulse = 900.0f;

	/** Flashbang: enemies in this range who can see it are blinded (seconds; half when it went off behind them). */
	UPROPERTY(EditAnywhere, Category="Flashbang", meta=(Units="cm"))
	float BlindRadius = 1500.0f;

	UPROPERTY(EditAnywhere, Category="Flashbang", meta=(Units="s"))
	float BlindDuration = 5.0f;

	/** Player white-out (s) when looking at it from close; shorter and fainter with distance and angle. */
	UPROPERTY(EditAnywhere, Category="Flashbang", meta=(Units="s"))
	float PlayerWhiteOut = 3.5f;

	/** AI hearing of the detonation: loudness and range (cm). */
	UPROPERTY(EditAnywhere, Category="Throwable")
	float NoiseLoudness = 5.0f;

	UPROPERTY(EditAnywhere, Category="Throwable", meta=(Units="cm"))
	float NoiseRange = 6000.0f;

	UPROPERTY(EditAnywhere, Category="Throwable")
	TObjectPtr<USoundBase> BounceSound;

	UPROPERTY(EditAnywhere, Category="Throwable")
	TObjectPtr<USoundBase> DetonationSound;

	/** 2D ear ringing for the player when it went off close by (frag) or in view (flashbang). */
	UPROPERTY(EditAnywhere, Category="Throwable")
	TObjectPtr<USoundBase> RingingSound;

	/** Optional smoke / sparks. */
	UPROPERTY(EditAnywhere, Category="Throwable")
	TObjectPtr<UNiagaraSystem> DetonationEffect;

	/** Optional scorch mark on the ground (deferred decal material) and its radius (cm). */
	UPROPERTY(EditAnywhere, Category="Throwable")
	TObjectPtr<UMaterialInterface> ScorchDecal;

	UPROPERTY(EditAnywhere, Category="Throwable", meta=(Units="cm"))
	float ScorchRadius = 120.0f;

	UPROPERTY(EditAnywhere, Category="Throwable")
	TSubclassOf<UCameraShakeBase> BlastShake;

private:

	void Detonate();
	void DetonateFrag(const FVector& Origin);
	void DetonateFlashbang(const FVector& Origin);
	void EndLight();

	UFUNCTION()
	void OnBounce(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	/** True if nothing static blocks the line between the blast and Point. */
	bool HasLineOfSight(const FVector& Origin, const FVector& Point, const AActor* Target) const;

	FTimerHandle FuseTimer;
	FTimerHandle LightTimer;
	FTimerHandle PawnCollisionTimer;
	double LastBounceTime = -1.0;
	bool bDetonated = false;
};
