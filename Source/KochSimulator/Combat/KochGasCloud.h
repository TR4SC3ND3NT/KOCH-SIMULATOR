// Tear gas for the Gasser special (Left 4 Dead's Spitter/Boomer roles): AKochGasGrenade arcs to its target and bursts
// into an AKochGasCloud, which burns the player standing in it (damage over time, the hurt feedback does the rest) and
// drifts the pepper mist effect around itself. The Gasser's body also bursts into a cloud when he dies. Only the player is
// hurt (KOCH's own gear filters it). Timer driven, no Tick. Owner: R3 combat.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KochGasCloud.generated.h"

class UNiagaraSystem;
class UProjectileMovementComponent;
class USoundBase;
class USphereComponent;
class UStaticMeshComponent;

UCLASS()
class KOCHSIMULATOR_API AKochGasCloud : public AActor
{
	GENERATED_BODY()

public:
	AKochGasCloud();

	/** cm */
	UPROPERTY(EditAnywhere, Category = "Koch|Gas", meta = (Units = "cm"))
	float Radius = 380.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Gas", meta = (Units = "s"))
	float Duration = 7.0f;

	/** Damage per second to the player inside (player health 500). */
	UPROPERTY(EditAnywhere, Category = "Koch|Gas")
	float DamagePerSecond = 22.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Gas")
	TObjectPtr<UNiagaraSystem> MistEffect;

	UPROPERTY(EditAnywhere, Category = "Koch|Gas")
	TObjectPtr<USoundBase> HissSound;

protected:
	virtual void BeginPlay() override;

private:
	void Pulse();

	FTimerHandle PulseTimer;
	double EndTime = 0.0;
};

UCLASS()
class KOCHSIMULATOR_API AKochGasGrenade : public AActor
{
	GENERATED_BODY()

public:
	AKochGasGrenade();

	/** Throws it from its spawn point so it lands at Target (a lobbed arc); false if no arc reaches. */
	bool LaunchAt(const FVector& Target);

	UPROPERTY(EditAnywhere, Category = "Koch|Gas")
	TSubclassOf<AKochGasCloud> CloudClass;

	/** Bursts this long after the throw even if it never hits anything. */
	UPROPERTY(EditAnywhere, Category = "Koch|Gas", meta = (Units = "s"))
	float Fuse = 2.5f;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, Category = "Koch|Gas")
	TObjectPtr<USphereComponent> Collision;

	UPROPERTY(VisibleAnywhere, Category = "Koch|Gas")
	TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere, Category = "Koch|Gas")
	TObjectPtr<UProjectileMovementComponent> Movement;

private:
	UFUNCTION()
	void HandleStop(const FHitResult& ImpactResult);

	void Burst();

	FTimerHandle FuseTimer;
	bool bBurst = false;
};
