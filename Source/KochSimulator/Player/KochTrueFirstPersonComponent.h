// True first person (bodycam style): the hero's full MetaHuman body is the one animated character the player sees,
// the camera sits at its eyes, and the weapon is held by the body's own hand, so arms, gun, reload, run and jump are
// one animation and nothing floats. Added to BP_KochPlayer; look and tuning come from UKochHeroAppearance (DA_Hero).
// How, without changing the weapon code: the template first-person arm rig stays as an invisible stand-in that still
// receives the weapon's montages; anything the weapon code attaches to it is moved to the same socket on the body, and
// each montage it starts is replayed on the body (remap table, else the same clip on the body's upper-body slot).
// The camera rides a rig placed at the stabilised eye point every frame (step bob damped, posture kept, horizon level
// from the control rotation); UKochViewMotionComponent's sight alignment and sway still act on the camera inside it.
// koch.TrueFirstPerson 0 (before the pawn spawns) keeps the old floating-arms setup for comparison. Owner: R4.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "KochTrueFirstPersonComponent.generated.h"

class ACharacter;
class UAnimInstance;
class UAnimMontage;
class UCameraComponent;
class UKochHeroAppearance;
class USceneComponent;
class USkeletalMeshComponent;

UCLASS(ClassGroup = (Koch), meta = (BlueprintSpawnableComponent))
class KOCHSIMULATOR_API UKochTrueFirstPersonComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UKochTrueFirstPersonComponent();

	/** Hero look and camera tuning. */
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson")
	TSoftObjectPtr<UKochHeroAppearance> Appearance;

	/** True once the body and camera were switched over (false: asset missing or disabled by cvar). */
	bool IsActive() const { return bActive; }

	/** The camera's parent; its world location is the stabilised eye point. */
	USceneComponent* GetCameraRig() const { return CameraRig; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void OnRegister() override;
	virtual void BeginPlay() override;

private:
	/** Body mesh and anim, camera rig: before any BeginPlay, so the stance and view-motion components see the new rig. */
	void SetupBodyAndCamera();

	/** Face, outfit and watch components that follow the body. */
	void AddBodyParts();

	/** Moves weapon and item meshes the weapon code attached to the hidden arm rig onto the body's same socket. */
	void AdoptRigAttachments();

	/** Keeps OnMontageStarted bound on the arm rig's anim instance (a new one with every weapon; OnAnimInitialized). */
	UFUNCTION()
	void BindRigMontages();

	UFUNCTION()
	void HandleRigMontageStarted(UAnimMontage* Montage);

	void UpdateCamera(float DeltaTime);

	UPROPERTY(Transient)
	TObjectPtr<UKochHeroAppearance> LoadedAppearance;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> CameraRig;

	UPROPERTY(Transient)
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Body;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> ArmRig;

	TWeakObjectPtr<UAnimInstance> BoundRigAnim;
	TWeakObjectPtr<ACharacter> Character;

	/** Eye point relative to the actor (cm, world axes): two low-pass layers, see UKochHeroAppearance. */
	FVector SlowEye = FVector::ZeroVector;
	FVector FastEye = FVector::ZeroVector;
	bool bHasEye = false;
	bool bActive = false;
};
