// Special infected, KOCH style (Left 4 Dead roles, our own looks and names: TODO_LORE): the director drops one in now
// and then between the squads so a fight is never only cover-shooting.
//  - AKochCharger (L4D Charger): riot officer behind a shield; roars, then sprints in a straight line and bowls the player
//    over. A wall stops him dazed with the shield down: the punish window. Flank him or bait the charge into a wall.
//  - AKochGasser (L4D Spitter/Boomer): keeps his distance and lobs tear gas that denies an area; bursts into a cloud when
//    he dies, so kill him away from you.
// Both run their own C++ loop on a 0.2 s timer (no StateTree); the Charger ticks only while charging.
// Blueprints with bodies come from Scripts/Unreal/ai/setup_specials.py. Owner: R3 AI; bodies R2.

#pragma once

#include "CoreMinimal.h"
#include "AI/KochEnemyCharacter.h"
#include "KochSpecials.generated.h"

class AKochGasCloud;
class AKochGasGrenade;
class UKochImpactEffectSet;
class USoundAttenuation;
class USoundBase;
class UStaticMeshComponent;

/** Shared bits: think timer, StateTree shutdown, player lookup, sounds. */
UCLASS(abstract)
class KOCHSIMULATOR_API AKochSpecialBase : public AKochEnemyCharacter
{
	GENERATED_BODY()

public:
	AKochSpecialBase();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** One decision step (0.2 s). */
	virtual void Think() {}

	APawn* GetPlayer() const;
	bool CanSee(const APawn& Player, float Range) const;
	void MoveTowards(const FVector& Goal, float Speed);
	void PlaySpecialSound(USoundBase* Sound, const FVector& Location) const;
	/** Cutscene, blinded, staggered or dead: he does nothing this step. */
	bool IsBusy() const;

	UPROPERTY(EditAnywhere, Category = "Koch|Special|Sound")
	TObjectPtr<USoundAttenuation> SoundAttenuation;

	UPROPERTY(EditAnywhere, Category = "Koch|Special|Sound")
	TObjectPtr<USoundBase> AlertSound;

	double NextRepathTime = 0.0;

private:
	void ThinkStep();

	FTimerHandle ThinkTimer;
	bool bStateTreeStopped = false;
};

UENUM(BlueprintType)
enum class EKochChargerState : uint8 { Approach, Windup, Charge, Dazed, Recover };

UCLASS(abstract)
class KOCHSIMULATOR_API AKochCharger : public AKochSpecialBase
{
	GENERATED_BODY()

public:
	AKochCharger();

	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

protected:
	virtual void BeginPlay() override;
	virtual void Think() override;

	/** Riot shield (placeholder slab until a model exists): blocks bullets physically while it is up. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Charger")
	TObjectPtr<UStaticMeshComponent> ShieldMesh;

	/** He charges from within this distance when he sees the player (cm). */
	UPROPERTY(EditAnywhere, Category = "Koch|Charger", meta = (Units = "cm"))
	float ChargeRange = 1600.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger", meta = (Units = "cm"))
	float MinChargeRange = 350.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger", meta = (Units = "s"))
	float WindupTime = 0.9f;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger", meta = (Units = "cm/s"))
	float ChargeSpeed = 950.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger", meta = (Units = "s"))
	float MaxChargeTime = 1.8f;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger")
	float ImpactDamage = 110.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger", meta = (Units = "cm/s"))
	float ImpactPush = 1100.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger", meta = (Units = "s"))
	float DazedTime = 2.6f;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger", meta = (Units = "s"))
	float ChargeCooldown = 4.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger", meta = (Units = "cm/s"))
	float ApproachSpeed = 330.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger|Sound")
	TObjectPtr<USoundBase> RoarSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger|Sound")
	TObjectPtr<USoundBase> ImpactSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger|Sound")
	TObjectPtr<USoundBase> ShieldBlockSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Charger")
	TObjectPtr<UKochImpactEffectSet> ImpactEffects;

private:
	void SetChargerState(EKochChargerState NewState, float Duration);
	void BeginCharge();
	void EndCharge(bool bHitWall);
	void SetShieldUp(bool bUp);

	EKochChargerState ChargerState = EKochChargerState::Approach;
	TWeakObjectPtr<APawn> ChargeTarget;
	FVector ChargeDirection = FVector::ForwardVector;
	double StateUntil = 0.0;
	double NextChargeTime = 0.0;
	double ChargeStartTime = 0.0;
	float DefaultMaxWalkSpeed = 0.0f;
	float DefaultAcceleration = 0.0f;
	bool bHitPlayer = false;
};

UCLASS(abstract)
class KOCHSIMULATOR_API AKochGasser : public AKochSpecialBase
{
	GENERATED_BODY()

public:
	AKochGasser();

	virtual float TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

protected:
	virtual void Think() override;

	UPROPERTY(EditAnywhere, Category = "Koch|Gasser")
	TSubclassOf<AKochGasGrenade> GrenadeClass;

	UPROPERTY(EditAnywhere, Category = "Koch|Gasser")
	TSubclassOf<AKochGasCloud> DeathCloudClass;

	/** He tries to stay between these distances from the player (cm). */
	UPROPERTY(EditAnywhere, Category = "Koch|Gasser", meta = (Units = "cm"))
	float PreferredMin = 1000.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Gasser", meta = (Units = "cm"))
	float PreferredMax = 2200.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Gasser", meta = (Units = "cm"))
	float ThrowRange = 2600.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Gasser", meta = (Units = "s"))
	float ThrowIntervalMin = 6.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Gasser", meta = (Units = "s"))
	float ThrowIntervalMax = 9.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Gasser", meta = (Units = "cm/s"))
	float MoveSpeed = 300.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Gasser|Sound")
	TObjectPtr<USoundBase> ThrowSound;

private:
	void Throw(const APawn& Player);

	double NextThrowTime = 0.0;
	bool bBurst = false;
};
