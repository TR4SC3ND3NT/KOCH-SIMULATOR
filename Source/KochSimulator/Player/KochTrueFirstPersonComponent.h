// True first person (bodycam style): the hero's full MetaHuman body is the one animated character the player sees,
// the camera sits at its eyes, and the weapon is held by the body's own hand, so arms, gun, reload, run and jump are
// one animation and nothing floats. Added to BP_KochPlayer; look and tuning come from UKochHeroAppearance (DA_Hero).
// How, without changing the weapon code: the template first-person arm rig stays as an invisible stand-in that still
// receives the weapon's montages; anything the weapon code attaches to it is moved to the same socket on the body, and
// each montage it starts is replayed on the body (remap table, else the same clip on the body's upper-body slot).
// The camera rides a rig placed at the stabilised eye point every frame (step bob damped, posture kept, horizon level
// from the control rotation); UKochViewMotionComponent's sight alignment and sway still act on the camera inside it.
// Held guns (koch.WeaponHold 1): the gun leaves the hand socket for WeaponPivot under the camera, posed by
// UKochViewMotionComponent, so it always points at the screen centre whatever the clip or stance does; the arms reach
// it by IK (UKochPlayerAnimInstance). Knife, spray and other items stay in the hand.
// koch.TrueFirstPerson 0 (before the pawn spawns) keeps the old floating-arms setup for comparison. Owner: R4.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Player/KochGripBake.h"
#include "KochTrueFirstPersonComponent.generated.h"

class ACharacter;
class UAnimInstance;
class UAnimMontage;
class UAnimSequenceBase;
class AKochHandItem;
class UCameraComponent;
class UKochHeroAppearance;
class UKochInventoryComponent;
class UKochWeaponData;
class AShooterWeapon;
class UKochViewMotionComponent;

/** What the arm IK needs about the held gun this frame (UKochTrueFirstPersonComponent::GetArmIKTargets). */
struct FKochGunHold
{
	/** The gun mesh's world transform as it will be rendered, and the gun relative to the hand_r bone. */
	FTransform GunWorld = FTransform::Identity;
	FTransform GunRelHand = FTransform::Identity;
	/** Gun space (cm / unit vectors): the left hand's grip point, the bore and the gun's up. */
	FVector LeftGrip = FVector::ZeroVector;
	FVector Forward = FVector::ForwardVector;
	FVector Up = FVector::UpVector;
	/** 0..1 through a magazine reload, negative otherwise. */
	float ReloadProgress = -1.0f;
	/** Right hand's knuckle on the pistol grip (gun space, cm), when the weapon data gives one. */
	FVector RightGrip = FVector::ZeroVector;
	bool bRightGrip = false;
	/** Finger wrap cylinders, gun space (see FKochWeaponGrip): handguard along the bore, pistol grip on its own axis. */
	FVector HandguardCentre = FVector::ZeroVector;
	float HandguardRadius = 0.0f;
	FVector PistolGripCentre = FVector::ZeroVector;
	FVector PistolGripAxis = FVector::DownVector;
	float PistolGripRadius = 0.0f;
	/** Trigger point, gun space (zero: none). */
	FVector TriggerPoint = FVector::ZeroVector;
	/** Authored first-person animation (koch.AuthoredArms): hand transforms (world, this frame's view) and each finger
	 *  joint relative to its hand, copied from the hidden reference arms. Empty / false: procedural hold. */
	bool bAuthored = false;
	FTransform AuthoredHandR = FTransform::Identity;
	FTransform AuthoredHandL = FTransform::Identity;
	const TArray<FName>* AuthoredFingerBones = nullptr;
	const TArray<FTransform>* AuthoredFingers = nullptr;
	/** Hands fitted to this gun's geometry (KochGrip::BakeHand), null until baked; BakeVersion changes with every bake. */
	const KochGrip::FBakedHand* LeftBake = nullptr;
	const KochGrip::FBakedHand* RightBake = nullptr;
	int32 BakeVersion = 0;
};
class USceneComponent;
class USkeletalMesh;
class UMaterialInterface;
class USkeletalMeshComponent;
class UStaticMeshComponent;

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

	/** A shot was fired: the authored arms (and gun) play their fire clip. */
	void NotifyFired();

	/** Hidden reference arms: first-person clips authored by an animator, attached under the camera like their demo.
	 *  Their hands, fingers and rifle drive the body's arm IK and the gun pivot (koch.AuthoredArms 1). Pack: Fab "First
	 *  Person Rifle Animation" by xidePunk Studio (free Personal licence), installed under /Game/FirstPersonRifleAnimations. */
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<USkeletalMesh> AuthoredArmsMesh;

	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftClassPtr<UAnimInstance> AuthoredArmsAnim;

	/** The pack's arms mesh is forearms only: the hands are its glove mesh, following the arms' pose (as in its demo). */
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<USkeletalMesh> AuthoredGlovesMesh;

	/** The one weapon the rifle pack animates (its AK); every other gun is held by the item arms on its own model. */
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<UKochWeaponData> AuthoredWeaponData;

	/** Pose whose closed right fist holds the knife and the spray (the rifle idle; see UKochItemArmsAnimInstance). */
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<UAnimSequenceBase> ItemArmsPose;

	/** Material for the forearms so they read as the hero's sleeves (null: the pack's bare skin). */
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<UMaterialInterface> SleeveMaterial;

	/** The pack's rigged AK (moving magazine and bolt) shown in place of the gun's static model, and its anim graph. */
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<USkeletalMesh> AuthoredGunMesh;

	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftClassPtr<UAnimInstance> AuthoredGunAnim;

	/** Arm montages: draw, holster, fire (hip / aimed), reload (with rounds left / empty); gun montages: fire, reload, empty. */
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<UAnimMontage> ArmsDraw;
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<UAnimMontage> ArmsHolster;
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<UAnimMontage> ArmsFire;
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<UAnimMontage> ArmsFireAimed;
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<UAnimMontage> ArmsReload;
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<UAnimMontage> ArmsReloadEmpty;
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<UAnimMontage> GunFire;
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<UAnimMontage> GunReload;
	UPROPERTY(EditAnywhere, Category = "Koch|TrueFirstPerson|Authored")
	TSoftObjectPtr<UAnimMontage> GunReloadEmpty;

	/** Held gun's pivot under the camera (origin = the gun's sight, X = its bore). */
	USceneComponent* GetWeaponPivot() const { return WeaponPivot; }

	/** Arm IK input for this frame: the gun's world transform (predicted from this frame's view, since the camera is
	 *  placed after the body animates), the gun relative to the hand_r bone and the left hand's grip point in gun space
	 *  (AShooterWeapon::GetLeftHandIKTransform). False: no gun on the pivot. */
	bool GetArmIKTargets(FKochGunHold& Out) const;

	/** The arms holding a one-handed item (null: authored arms off). */
	USkeletalMeshComponent* GetItemArms() const { return ItemArms; }

	/** The grenade shown in the throwing hand (null: authored arms off). */
	UStaticMeshComponent* GetThrowGrenade() const { return ThrowGrenade; }

	/** Progress of the rifle's guitar case sequence (0 packed .. 1 in hand; packing runs backwards); negative: none. */
	float GetCaseProgress() const { return CaseProgress; }

	/** The pack's arms and rifle (null: authored arms off; koch.PoseTest diagnostics). */
	USkeletalMeshComponent* GetAuthoredArms() const { return AuthoredArms; }
	USkeletalMeshComponent* GetAuthoredGun() const { return AuthoredGun; }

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

	/** Moves a newly drawn gun from the hand socket onto WeaponPivot, and back when it leaves the hand. */
	void UpdateHeldGun();

	/** Fits the wristwatch to the posed left forearm (once, on the first animated frame) and pins it to the twist bone. */
	void PlaceWatch();

	/** Once the held gun is ready (drawn, not reloading) and the arms have settled on it: fits both hands to its triangles. */
	void BakeGrip();

	/** Creates the hidden reference arms and the visible authored gun (BeginPlay; false: pack missing or cvar off). */
	bool SetupAuthoredArms();

	/** Per frame with a gun on the pivot: authored state (aim, montages), the pivot pose and the hand / finger copy. */
	void UpdateAuthoredArms();

	/** Per frame: the knife / spray arms follow the held one-handed item, shown while it is out. */
	void UpdateItemArms();

	/** Per frame while the inventory's throw runs: the grenade's path (the left hand of the item arms takes it, winds up
	 *  beside the head and swings it forward to the inventory's release point; with a gun up only that left arm shows). */
	void UpdateThrowArms();

	/** Per frame while the rifle comes out of / goes into the guitar case (the inventory's draw from / holster into it):
	 *  the case swung round into view, its zip, the rifle's path between the case and the hold. */
	void UpdateCaseArms();

	/** Per frame: each hand's goal for the item arms (case sequence, else the item and the throw) and which arms show. */
	void ApplyArms();

	/** Plays an arm or gun montage, stretched to Seconds when positive (reloads end with the gameplay reload). */
	static void PlayAuthored(USkeletalMeshComponent* Mesh, const TSoftObjectPtr<UAnimMontage>& Montage, float Seconds = 0.0f);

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

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> WeaponPivot;

	UPROPERTY(Transient)
	TObjectPtr<UKochViewMotionComponent> ViewMotion;

	UPROPERTY(Transient)
	TObjectPtr<UKochInventoryComponent> Inventory;

	/** The gun mesh now on the pivot, the hand socket it came from, and the gun relative to hand_r there. */
	TWeakObjectPtr<USkeletalMeshComponent> HeldGun;
	TWeakObjectPtr<AShooterWeapon> HeldWeapon;
	FName HeldGunSocket;
	FTransform GunRelHand = FTransform::Identity;

	/** The held gun's triangles and the hands fitted to them (see KochGripBake.h). */
	KochGrip::FTriangles GunTriangles;
	KochGrip::FBakedHand BakedLeft;
	KochGrip::FBakedHand BakedRight;
	int32 BakeVersion = 0;
	bool bGripBaked = false;
	double GunAdoptedTime = 0.0;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> AuthoredArms;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> AuthoredGun;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> AuthoredGloves;

	/** Outfit pieces following the body (their sleeves hide with the body's arms while the authored arms show). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMeshComponent>> OutfitParts;

	/** Arms holding the knife or the spray: the same meshes, IK'd onto the item. */
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> ItemArms;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> ItemGloves;

	/** The item ItemArms hold now. */
	TWeakObjectPtr<AKochHandItem> ArmsItem;

	/** The grenade in the throwing hand (the throwable class's own model), and the throw being shown. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> ThrowGrenade;
	bool bThrowShown = false;
	bool bThrowFromGun = false;
	float ThrowBlend = 0.0f;

	/** A gun on the pivot that is not the pack's AK (pistol, SMG, shotgun, LMG): the item arms hold it, each hand on its
	 *  grip frames (bore frames at the pistol grip and the support point, in the gun mesh's space; see UpdateItemGun). */
	TWeakObjectPtr<USkeletalMeshComponent> ItemGun;
	FTransform ItemGunRight = FTransform::Identity;
	FTransform ItemGunLeft = FTransform::Identity;
	bool bItemGunLeftWraps = false;   // no support point (pistol): the left fist wraps the right

	/** Tracks the held non-AK gun and measures its grip frames from its sockets. */
	void UpdateItemGun();

	/** True when the held weapon is the one the rifle pack animates (its data is AuthoredWeaponData). */
	bool IsAuthoredWeapon(const AShooterWeapon* Weapon) const;

	/** The guitar case in first person during the case sequence, and the sequence: progress (negative: none), start,
	 *  its two parts (draw: unzip, raise; holster: lower, zip, in seconds) and the rifle's frame this frame. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> CaseView;
	float CaseProgress = -1.0f;
	double CaseStartTime = 0.0;
	float CaseFirst = 0.0f;
	float CaseSecond = 0.0f;
	bool bCaseDraw = false;
	uint8 LastCaseHandsState = 0;
	FTransform CaseGunInView = FTransform::Identity;

	/** With a gun or item up, the pack's first-person arms (made for this close view) are shown and the body's arms hidden. */
	void ShowArms(USkeletalMeshComponent* Arms, USkeletalMeshComponent* Gloves, bool bShow);

	/** Creates one set of first-person arms under the camera: sleeves, gloves following them, hidden. */
	USkeletalMeshComponent* CreateArms(const TCHAR* Name, USkeletalMesh* ArmsAsset, UClass* AnimClass, TObjectPtr<USkeletalMeshComponent>& OutGloves);

	/** The authored rifle's frame in the pivot's terms (origin = rear sight, X = sight line), from the pack's aim pose. */
	FTransform AuthoredGunInPivot = FTransform::Identity;
	bool bAuthoredActive = false;
	bool bAuthoredOnGun = false;
	bool bWasReloading = false;
	uint8 LastHandsState = 0; // EKochHandsState of the last tick
	TArray<FName> AuthoredFingerBones;
	TArray<FTransform> AuthoredFingers;
	FTransform AuthoredHandRInView = FTransform::Identity;
	FTransform AuthoredHandLInView = FTransform::Identity;

	TWeakObjectPtr<UAnimInstance> BoundRigAnim;
	TWeakObjectPtr<ACharacter> Character;

	/** Eye point relative to the actor (cm, world axes): two low-pass layers, see UKochHeroAppearance. */
	FVector SlowEye = FVector::ZeroVector;
	FVector FastEye = FVector::ZeroVector;
	bool bHasEye = false;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Watch;
	bool bWatchPlaced = false;

	/** Filtered height of the capsule's base the eye is placed from (cm, world). */
	double BaseZ = 0.0;
	bool bActive = false;
};
