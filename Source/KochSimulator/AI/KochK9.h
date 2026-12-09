// K9 security dog released by the boss: a fast melee runner that bites. Placeholder body (engine shapes) until a dog
// model is licensed. Own simple chase/bite loop on Tick (only a couple exist at once). Spawned by AKochBoss.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "KochK9.generated.h"

class USoundBase;
class UStaticMeshComponent;

UCLASS()
class KOCHSIMULATOR_API AKochK9 : public ACharacter
{
	GENERATED_BODY()

public:
	AKochK9();

	bool IsAlive() const { return Health > 0.0f; }

	virtual float TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Bark on release. */
	UPROPERTY(EditAnywhere, Category = "Koch|K9")
	TObjectPtr<USoundBase> BarkSound;

	UPROPERTY(EditAnywhere, Category = "Koch|K9")
	TObjectPtr<USoundBase> BiteSound;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, Category = "Koch|K9")
	TObjectPtr<UStaticMeshComponent> BodyMesh;

	UPROPERTY(VisibleAnywhere, Category = "Koch|K9")
	TObjectPtr<UStaticMeshComponent> HeadMesh;

	UPROPERTY(EditAnywhere, Category = "Koch|K9", meta = (ClampMin = 1))
	float MaxHealth = 60.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|K9", meta = (Units = "cm/s"))
	float RunSpeed = 720.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|K9")
	float BiteDamage = 9.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|K9", meta = (Units = "cm"))
	float BiteRange = 140.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|K9", meta = (Units = "s"))
	float BiteInterval = 1.0f;

private:
	void Die();

	float Health = 0.0f;
	double NextBiteTime = 0.0;
	double NextMoveTime = 0.0;
	float BobPhase = 0.0f;
};
