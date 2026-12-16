// The giant of the fourth floor of Block C: a zombie one and a half times a man's size with a boss's health. Slow and
// readable, Souls style: every blow is announced, hurts a lot and leaves him open afterwards.
//  - sweep (close): two wide blows; step back out of reach
//  - slam (middle): both fists into the floor, a shock wave around them; keep away or behind him
//  - charge (far): a straight run; side-step it, a wall stops and dazes him
//  - below half his health he roars once: faster, shorter pauses
// Spawned as a boss by AKochEncounter (AI_Enc_Giant), body BP_Boss_Giant (Scripts/Unreal/ai/setup_giant.py). Owner: R3 AI.

#pragma once

#include "CoreMinimal.h"
#include "AI/KochSpecials.h"
#include "KochBrute.generated.h"

class UAnimSequenceBase;
class UKochZombieAnimInstance;

UCLASS()
class KOCHSIMULATOR_API AKochBrute : public AKochSpecialBase
{
	GENERATED_BODY()

public:
	AKochBrute();

	virtual void Tick(float DeltaSeconds) override;

	/** Times a man's size; the corridor of Block C is 3 m high. */
	UPROPERTY(EditAnywhere, Category = "Koch|Giant")
	float Size = 1.42f;

	/** cm/s, calm and enraged. */
	UPROPERTY(EditAnywhere, Category = "Koch|Giant")
	float WalkSpeed = 190.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Giant")
	float RageSpeed = 300.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Giant")
	float ChargeSpeed = 760.0f;

	/** Easy, Medium, Hard (the player has 500 health). */
	UPROPERTY(EditAnywhere, Category = "Koch|Giant")
	FVector SweepDamage = FVector(45.0, 75.0, 110.0);

	UPROPERTY(EditAnywhere, Category = "Koch|Giant")
	FVector SlamDamage = FVector(70.0, 115.0, 165.0);

	UPROPERTY(EditAnywhere, Category = "Koch|Giant")
	FVector ChargeDamage = FVector(60.0, 95.0, 140.0);

protected:
	virtual void BeginPlay() override;
	virtual void Think() override;

private:
	enum class EMove : uint8 { Stalk, Sweep, Slam, ChargeWindup, Charge, Recover, Roar };

	void Begin(EMove NewMove, float Seconds);
	void StartSweep(const APawn& Player);
	void StartSlam(const APawn& Player);
	void StartCharge(const APawn& Player);
	void StartRoar();
	void LandSweep();
	void LandSlam();
	void EndCharge(bool bWall);
	/** Damage and a shove for everyone... there is one player. */
	void Strike(APawn& Player, const FVector& ByDifficulty, float Push, float Up);
	/** The ground shakes under the player, less with distance. */
	void Shake(float Degrees, float MaxDistance) const;
	void PlayGiantSound(const TCHAR* Name, float Volume, float Pitch = 1.0f) const;
	void FaceTowards(const FVector& Point);

	UPROPERTY(Transient)
	TObjectPtr<UKochZombieAnimInstance> Anim;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> SweepClip;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> SweepBackClip;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> SlamClip;

	EMove Move = EMove::Stalk;
	double MoveUntil = 0.0;
	double NextAttack = 0.0;
	double NextCharge = 0.0;
	double ChargeStarted = 0.0;
	FVector ChargeDirection = FVector::ForwardVector;
	FTimerHandle StrikeTimer;
	FTimerHandle SecondStrikeTimer;
	float StepDistance = 0.0f;
	bool bRaging = false;
	bool bChargeHit = false;
	bool bMet = false;
};
