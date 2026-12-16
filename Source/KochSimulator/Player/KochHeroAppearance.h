// The hero's look and true-first-person setup, as data: MetaHuman body (with the weapon grip socket), face for the
// shadow, outfit parts, wristwatch, unarmed anim class, eye placement and camera stabilisation, and which first-person
// rig montages the body plays instead. Read by UKochTrueFirstPersonComponent. Asset: DA_Hero, made by
// Scripts/Unreal/story/setup_hero_true_fp.py. Swap the body or outfit (e.g. a suit) by editing this asset only. Owner: R4.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "KochHeroAppearance.generated.h"

class UAnimInstance;
class UAnimMontage;
class UMaterialInterface;
class USkeletalMesh;
class UStaticMesh;

/** One outfit piece (jacket, trousers, shoes...) that follows the body's pose. */
USTRUCT(BlueprintType)
struct FKochHeroPart
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hero")
	TSoftObjectPtr<USkeletalMesh> Mesh;

	/** Per-slot overrides; empty keeps the mesh's own materials. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hero")
	TArray<TSoftObjectPtr<UMaterialInterface>> Materials;
};

/** A first-person-rig montage and what the body plays instead (e.g. the arms' shot kick -> Lyra's full-body additive kick). */
USTRUCT(BlueprintType)
struct FKochMontageRemap
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hero")
	TObjectPtr<UAnimMontage> Source;

	/** Null: the body ignores this montage. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hero")
	TObjectPtr<UAnimMontage> Target;

	/** Stretch Target so it lasts as long as Source (reloads and draws must end with the gameplay timer). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hero")
	bool bMatchLength = true;
};

UCLASS(BlueprintType)
class KOCHSIMULATOR_API UKochHeroAppearance : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Editor-script helper (Python cannot write socket names): gives Mesh a socket with SourceMesh's SocketName
	 *  placement, replacing an existing one. Used to put the weapon grip socket on the hero body. */
	UFUNCTION(BlueprintCallable, Category = "Koch|Hero")
	static bool CopyMeshSocket(USkeletalMesh* Mesh, const USkeletalMesh* SourceMesh, FName SocketName);

	/** MetaHuman body; must carry the weapon socket (AShooterCharacter::FirstPersonWeaponSocket, "HandGrip_R"). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	TSoftObjectPtr<USkeletalMesh> BodyMesh;

	/** Face; never seen by the player (world-space representation), it gives the shadow and mirrors a head. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	TSoftObjectPtr<USkeletalMesh> FaceMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	TArray<FKochHeroPart> Outfit;

	/** Per-slot overrides for the body and face (a MetaHuman Blueprint sets its skin on the components, not the meshes);
	 *  empty keeps the meshes' own. Used by AKochCinematicCharacter. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	TArray<TSoftObjectPtr<UMaterialInterface>> BodyMaterials;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	TArray<TSoftObjectPtr<UMaterialInterface>> FaceMaterials;

	/** Body anim with no weapon out (weapons bring their own: UKochWeaponData::ThirdPersonAnimClass). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	TSubclassOf<UAnimInstance> UnarmedAnimClass;

	/** Slot of the body anim graph that plays the arms' montages (reload, draw) when no remap entry matches. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	FName UpperBodySlot = TEXT("UpperBody");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	TArray<FKochMontageRemap> MontageRemaps;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Watch")
	TSoftObjectPtr<UStaticMesh> WatchMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Watch")
	FName WatchSocket = TEXT("hand_l");

	/** Watch in the measured wrist frame (cm, degrees): X along the forearm toward the hand, Z out of the back of the
	 *  wrist; e.g. X -4 = four centimetres up the forearm from the wrist joint. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Watch")
	FTransform WatchTransform;

	/** Bone the eyes ride on. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera")
	FName HeadBone = TEXT("head");

	/** Eye position from the head bone in view space (cm): X forward, Z up. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera")
	FVector EyeOffset = FVector(9.0, 0.0, 8.0);

	/** Low-pass of the eye position (Hz): the slow layer keeps posture and crouch, the fast layer is the step bob. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera", meta = (ClampMin = 0.1, Units = "Hz"))
	float PostureFrequency = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera", meta = (ClampMin = 0.1, Units = "Hz"))
	float BobFrequency = 6.0f;

	/** Share of the head's step bob that reaches the camera (0 = rock steady, 1 = raw head). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera", meta = (ClampMin = 0, ClampMax = 1))
	float BobKeep = 0.35f;
};
