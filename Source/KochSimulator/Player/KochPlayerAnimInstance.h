// Anim instance of the hero's true-first-person body (ABP_KochPlayer_Rifle / _Pistol: duplicates of the enemy Lyra
// graphs reparented here by Scripts/Unreal/story/setup_hero_true_fp.py). Everything UKochEnemyAnimInstance gives the
// enemy graph (speed, direction, crouch, air, aim pitch/yaw from the control rotation, so the gun points where the
// player looks) plus player state for graph additions (aiming, sprinting, weapon out, left-hand IK weight) and jump /
// landing one-shots, since the enemy graph has no jump states. Owner: R4.

#pragma once

#include "CoreMinimal.h"
#include "AI/KochEnemyAnimInstance.h"
#include "KochPlayerAnimInstance.generated.h"

class UKochStanceComponent;
class UAnimSequenceBase;

UCLASS()
class KOCHSIMULATOR_API UKochPlayerAnimInstance : public UKochEnemyAnimInstance
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "Koch|Player")
	bool bAiming = false;

	UPROPERTY(BlueprintReadOnly, Category = "Koch|Player")
	bool bSprinting = false;

	UPROPERTY(BlueprintReadOnly, Category = "Koch|Player")
	bool bWeaponDrawn = false;

	/** 1 = left hand pinned to the weapon's handguard (Two Bone IK in the graph); 0 while an upper-body montage
	 *  (reload, draw, melee) moves the hand itself. Blended, so the hand does not snap. */
	UPROPERTY(BlueprintReadOnly, Category = "Koch|Player")
	float LeftHandIKAlpha = 1.0f;

	/** Upper-body montage slot whose activity turns the left-hand IK off. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	FName UpperBodySlot = TEXT("UpperBody");

	/** Left-hand IK blend speed (1/s). */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player", meta = (ClampMin = 1))
	float LeftHandIKBlendSpeed = 12.0f;

	/** Jump take-off and landing, played on JumpSlot (the graph has no jump states; set by setup_hero_true_fp.py). */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	TObjectPtr<UAnimSequenceBase> JumpStartClip;

	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	TObjectPtr<UAnimSequenceBase> LandClip;

	/** "UpperBody" until the graph gets a full-body slot; then "FullBody" so the legs tuck too. */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player")
	FName JumpSlot = TEXT("UpperBody");

	/** Falls shorter than this (s) land without the landing clip (steps, kerbs). */
	UPROPERTY(EditDefaultsOnly, Category = "Koch|Player", meta = (ClampMin = 0, Units = "s"))
	float MinFallForLand = 0.3f;

protected:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

private:
	TWeakObjectPtr<UKochStanceComponent> Stance;
	bool bWasInAir = false;
	float AirTime = 0.0f;
};
