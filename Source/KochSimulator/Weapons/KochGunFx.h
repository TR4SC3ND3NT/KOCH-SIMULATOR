// How a shot looks, without a Niagara system per shot: UKochMuzzleFxComponent shows a random additive flash sprite at
// the muzzle for a frame or two and a wisp of smoke after a burst; UKochGunFxSubsystem draws the occasional tracer as
// a thin unlit streak from a small pool of mesh components that tick only while one is in flight.
// Used by AShooterWeapon. Guns without data (enemies) borrow the effects of the first data-driven gun in the world.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "Weapons/KochWeaponData.h"
#include "KochGunFx.generated.h"

class UMaterialBillboardComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS()
class KOCHSIMULATOR_API UKochGunFxSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:

	/** A streak flying from Start along Direction at Speed (cm/s) until the first thing in its way (one trace). */
	void SpawnTracer(const FKochGunEffects& Effects, const FVector& Start, const FVector& Direction, float Speed, const AActor* Shooter);

	/** The first data-driven gun registers its effects; guns without data use them (enemy flashes and tracers). */
	void RegisterDefaults(const FKochGunEffects& Effects);
	const FKochGunEffects* GetDefaults() const { return bHasDefaults ? &Defaults : nullptr; }

	/** Tracers in flight now (tests). */
	int32 GetNumActive() const { return ActiveTracers; }

	//~Begin FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return ActiveTracers > 0; }
	virtual TStatId GetStatId() const override;
	//~End FTickableGameObject

	/** Tracers in flight at most; a new one beyond this reuses the oldest. */
	static constexpr int32 MaxTracers = 48;

	/**
	 * Fastest a tracer is drawn (cm/s). A 715 m/s round crosses 20 m in under two frames and is never seen; on camera real
	 * tracers read as slower, longer streaks. Only the streak is slowed: the round itself hits at its real speed.
	 */
	static constexpr float TracerVisualSpeed = 25000.0f;

	/**
	 * Streak width: at least TracerMinWidth (cm), growing with distance from the camera (cm per cm) so a far tracer stays about
	 * 3 px wide at 1080p. Thinner streaks (the data's 0.6 cm) were wiped out by temporal anti-aliasing and never seen.
	 */
	static constexpr float TracerMinWidth = 2.5f;
	static constexpr float TracerWidthPerDistance = 0.003f;


	/** Tracers stop at the first hit within this range (cm). */
	static constexpr float MaxTracerRange = 15000.0f;

protected:

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:

	struct FTracerState
	{
		FVector Start = FVector::ZeroVector;
		FVector Direction = FVector::ForwardVector;
		double Travelled = 0.0;
		double Distance = 0.0;
		float Speed = 0.0f;
		float Length = 0.0f;
		float Width = 0.0f;
		double StartTime = 0.0;
		bool bActive = false;
	};

	UStaticMeshComponent* AcquireTracer(int32& OutIndex);

	/** M_KochTracerSolid when the content has it, else the data's material. */
	UMaterialInterface* GetStreakMaterial(UMaterialInterface* DataTracer);

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> SolidStreak;
	bool bStreakLoaded = false;

	UPROPERTY(Transient)
	TObjectPtr<AActor> PoolOwner;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Pool;

	TArray<FTracerState> States;
	int32 ActiveTracers = 0;
	int32 NextTracer = 0;

	UPROPERTY(Transient)
	FKochGunEffects Defaults;
	bool bHasDefaults = false;
};

/** Muzzle flash sprite and post-burst smoke of one gun. Lives on AShooterWeapon; attached to the visible gun mesh. */
UCLASS(ClassGroup=(Koch))
class KOCHSIMULATOR_API UKochMuzzleFxComponent : public USceneComponent
{
	GENERATED_BODY()

public:

	UKochMuzzleFxComponent();

	/** Puts the sprites on Mesh's Socket (+ Offset, socket space, cm); bFirstPerson renders them with the first-person view. */
	void Setup(USceneComponent* Mesh, FName Socket, const FVector& Offset, bool bFirstPerson, bool bOwnerOnly);

	/** One round fired: a random flash for FlashTime seconds. */
	void OnShot(const FKochGunEffects& Effects, float FlashTime);

	/** The trigger was released after ShotsInBurst rounds: smoke if the burst was long enough. */
	void OnBurstEnd(const FKochGunEffects& Effects, int32 ShotsInBurst);

	/** Seconds the smoke wisp lasts (its material fades over the same time from the StartTime parameter). */
	static constexpr float SmokeTime = 1.4f;

private:

	void HideFlash();
	void HideSmoke();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialBillboardComponent> Flash;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialBillboardComponent> SmokeSprite;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SmokeMaterial;

	FTimerHandle FlashTimer;
	FTimerHandle SmokeTimer;
};
