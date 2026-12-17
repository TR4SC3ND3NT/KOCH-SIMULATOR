// Pudge: a big, slow enemy that ambushes (Pinky role) and throws a meat hook, guessing where the player will be.
// BP_Enemy_Pudge sets BodyMesh. Driven by AKochHookAIController; no weapon. The body has no clips: posed in code.
// Model: "Pudge" by muddyriversoff, CC-BY-4.0, sketchfab.com/3d-models/pudge-8dbdff217f074b8ba13e1473c113bdfd
// Donk's AK model: "AK-47" by lokeig, CC-BY-NC-4.0, sketchfab.com/3d-models/ak-47-384565b1779c450b90397232163e4e6d

#pragma once

#include "CoreMinimal.h"
#include "KochEnemyCharacter.h"
#include "KochHookEnemy.generated.h"

class AKochMeatHook;
class UPoseableMeshComponent;
class USkeletalMesh;

/** Hook timing per difficulty. */
USTRUCT(BlueprintType)
struct FKochHookTuning
{
	GENERATED_BODY()

	/** Wind-up before the hook leaves the hand: the player's cue to dodge. */
	UPROPERTY(EditAnywhere, meta = (ClampMin = 0.1, Units = "s"))
	float WindupTime = 0.6f;

	UPROPERTY(EditAnywhere, meta = (ClampMin = 100, Units = "cm/s"))
	float HookSpeed = 1700.0f;

	UPROPERTY(EditAnywhere, meta = (ClampMin = 0, Units = "s"))
	float Cooldown = 6.0f;
};

UCLASS()
class KOCHSIMULATOR_API AKochHookEnemy : public AKochEnemyCharacter
{
	GENERATED_BODY()

public:
	AKochHookEnemy();

	virtual void Tick(float DeltaSeconds) override;

	/** True while winding up or while the hook is out: he stands still. */
	bool IsHooking() const;

	/** Skeletal body; scaled to BodyHeight and turned to face forward at spawn. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Body")
	TObjectPtr<USkeletalMesh> BodyMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Body", meta = (ClampMin = 50, Units = "cm"))
	float BodyHeight = 205.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Hook")
	TMap<EKochDifficulty, FKochHookTuning> HookTuning;

	/** Throws only inside this distance band (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Hook")
	float MinHookRange = 350.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Hook")
	float MaxHookRange = 1800.0f;

	/**
	 * Chop at arm's length (the hook itself only pulls), cleaver and hook arm in turn: the arm goes up for CleaveWindup, then comes
	 * down on whoever still stands there. Damage per difficulty Easy, Medium, Hard.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Cleave")
	FVector CleaveDamage = FVector(12.0, 20.0, 30.0);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Cleave", meta = (Units = "cm"))
	float CleaveRange = 190.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Cleave", meta = (Units = "s"))
	float CleaveInterval = 1.7f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Cleave", meta = (Units = "s"))
	float CleaveWindup = 0.5f;

protected:
	virtual void BeginPlay() override;

private:
	/** Posed bone: index in the skeleton plus its reference-pose transform in component space. */
	struct FPosedBone
	{
		FName Name;
		FTransform Local;           // relative to the parent, reference pose
		FQuat ParentRotation;       // parent's component-space rotation, reference pose
		int32 Parent = INDEX_NONE;  // index into Bones when the parent is posed too
		FTransform Component;       // current component-space transform
	};

	void SetUpBody();
	int32 AddPosedBone(const TCHAR* Prefix, int32 PosedParent = INDEX_NONE);
	void UpdateHook(float DeltaSeconds);
	void UpdateCleave(float DeltaSeconds);
	bool CanReach(const AActor& Target, float Range) const;
	void LandCleave(APawn& Target);

	/** Degrees the chopping arm is raised forward now. */
	float CleaveAngle() const;
	void ThrowHook(const AActor& Target, const FKochHookTuning& Hook);
	FKochHookTuning CurrentHookTuning() const;
	void UpdatePose(float DeltaSeconds);

	UPROPERTY(VisibleAnywhere, Category = "Koch|Body")
	TObjectPtr<UPoseableMeshComponent> Body;

	TWeakObjectPtr<AKochMeatHook> ActiveHook;
	TArray<FPosedBone> Bones;
	FName HandHook;  // the hook in his hand, hidden while the thrown one is out
	FName HookWrist;
	bool bHandHookHidden = false;
	FVector SideAxis = FVector::RightVector; // component space; limbs swing around it
	FTransform BodyBase;                     // relative transform of Body when standing

	float WindupLeft = 0.0f;
	double NextHookTime = 0.0;
	double NextCleaveTime = 0.0;
	float CleaveTime = -1.0f; // s into the chop, below zero: none
	bool bCleaveLeft = true;
	float WalkPhase = 0.0f;
	float ThrowBlend = 0.0f;
	float DeathBlend = 0.0f;

	int32 ThighL = INDEX_NONE, ThighR = INDEX_NONE, KneeL = INDEX_NONE, KneeR = INDEX_NONE;
	int32 ArmL = INDEX_NONE, ArmR = INDEX_NONE, ElbowR = INDEX_NONE;
};
