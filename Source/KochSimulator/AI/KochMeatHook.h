// A thrown meat hook: flies straight (dodgeable), pulls a hit player toward the thrower, then slows them. No damage.
// Spawned by AKochHookEnemy.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KochMeatHook.generated.h"

class ACharacter;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;

UCLASS()
class KOCHSIMULATOR_API AKochMeatHook : public AActor
{
	GENERATED_BODY()

public:
	AKochMeatHook();

	/** Thrower is the actor the chain starts at; Speed cm/s, Range cm. Call right after spawning. */
	void Launch(ACharacter* InThrower, const FVector& Direction, float InSpeed, float InRange);

	virtual void Tick(float DeltaSeconds) override;

	/** Where the hook leaves the thrower, relative to the thrower (cm). */
	static FVector HandOffset(const AActor& Thrower);

	/** The thrower's wrist in world space: the chain ends there. Updated by the thrower each tick. */
	void SetChainEnd(const FVector& Wrist) { ChainEnd = Wrist; bHasChainEnd = true; }

	/** Player speed while dragged (cm/s) and the longest drag (s). */
	UPROPERTY(EditAnywhere, Category = "Koch|Hook")
	float PullSpeed = 1200.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hook")
	float MaxPullTime = 0.9f;

	/** The drag stops this far in front of the thrower (cm). */
	UPROPERTY(EditAnywhere, Category = "Koch|Hook")
	float PullStopDistance = 220.0f;

	/** Speed fraction and duration of the slow after the drag. */
	UPROPERTY(EditAnywhere, Category = "Koch|Hook", meta = (ClampMin = 0.05, ClampMax = 1))
	float SlowScale = 0.45f;

	UPROPERTY(EditAnywhere, Category = "Koch|Hook", meta = (ClampMin = 0, Units = "s"))
	float SlowDuration = 3.0f;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class EState : uint8 { Flying, Pulling, Returning };

	void UpdateFlight(float DeltaSeconds);
	void UpdatePull(float DeltaSeconds);
	void ReleaseVictim(bool bApplySlow);
	void UpdateChain();

	UPROPERTY(VisibleAnywhere, Category = "Koch|Hook")
	TObjectPtr<UStaticMeshComponent> Head;

	UPROPERTY(VisibleAnywhere, Category = "Koch|Hook")
	TObjectPtr<UInstancedStaticMeshComponent> Chain; // one instance per link, the unused ones shrunk away

	TWeakObjectPtr<ACharacter> Thrower;
	TWeakObjectPtr<ACharacter> Victim;
	EState State = EState::Flying;
	FVector FlightDirection = FVector::ForwardVector;
	float Speed = 1600.0f;
	float Range = 1800.0f;
	float Travelled = 0.0f;
	float PullTime = 0.0f;
	FVector ChainEnd = FVector::ZeroVector;
	bool bHasChainEnd = false;
	TArray<FTransform> Links; // reused every tick
};
