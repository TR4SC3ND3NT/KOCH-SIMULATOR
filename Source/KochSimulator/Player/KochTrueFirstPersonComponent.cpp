// See KochTrueFirstPersonComponent.h.

#include "Player/KochTrueFirstPersonComponent.h"
#include "Player/KochHeroAppearance.h"
#include "Player/KochViewMotionComponent.h"
#include "Weapons/KochInventoryComponent.h"
#include "Variant_Shooter/Weapons/ShooterWeapon.h"
#include "Weapons/KochWeaponData.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Player/KochStanceComponent.h"
#include "UObject/UnrealType.h"
#include "KochSimulatorCharacter.h"
#include "KochSimulator.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"

namespace
{
	TAutoConsoleVariable<int32> CVarKochTrueFirstPerson(
		TEXT("koch.TrueFirstPerson"), 1,
		TEXT("1: the player sees his own MetaHuman body and holds the weapon in its hands (read when the pawn spawns). 0: template arms."),
		ECVF_Default);

	TAutoConsoleVariable<int32> CVarKochWeaponHold(
		TEXT("koch.WeaponHold"), 1,
		TEXT("1: held guns sit on a camera pivot (always aimed at the screen centre) and the arms reach them by IK. 0: the clip holds the gun."),
		ECVF_Default);

	const FName TrueFpHandBone(TEXT("hand_r"));
	const FName TrueFpHandBoneL(TEXT("hand_l"));

	TAutoConsoleVariable<int32> CVarKochAuthoredArms(
		TEXT("koch.AuthoredArms"), 1,
		TEXT("1: hands, fingers and gun motion come from the authored first-person clips (when the pack is installed). 0: procedural hold."),
		ECVF_Default);

	// the pack demo's layout: arms under the camera, the rifle on hand_r (BP_DemoCharacter in /Game/FirstPersonRifleAnimations)
	const FTransform AuthoredArmsInCamera(FRotator(0.0, -89.999999, 0.0), FVector(7.0, 0.0, -162.61403));
	const FTransform AuthoredGunOnHand(FRotator(-10.451844, 167.601919, 11.114348), FVector(-8.663722, 2.838672, 0.827358));
	// the rifle's sight line in its own space, read from the pack's aim pose (the camera ray in AS_Rifle_ADS_Pose):
	// rear notch at (25.4, 0, 12.97), line along (1, 0.001, -0.0112), up (0.0112, 0.0133, 1); see Scripts/Unreal/anim
	const FTransform AuthoredPivotInGun(FRotationMatrix::MakeFromXZ(FVector(0.99994, 0.001, -0.0112), FVector(0.0112, 0.0133, 0.9998)).ToQuat(),
		FVector(25.4, 0.0, 12.97));
	const TCHAR* const AuthoredDigits[] = { TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };

	constexpr double TrueFpTeleportDistance = 60.0; // cm the eye may jump in a frame before the filters reset
	constexpr float TrueFpStepFrequency = 6.0f;     // Hz the view follows a kerb or stair step the capsule took at once
	constexpr double TrueFpMaxStepLag = 30.0;       // cm the view may trail a step
	constexpr float TrueFpBlendIn = 0.15f;          // s, replayed arm montages on the body
	constexpr float TrueFpBlendOut = 0.2f;

	/** Frame-rate independent low-pass step towards Target at Frequency (Hz). */
	FVector TrueFpLowPass(const FVector& Current, const FVector& Target, float Frequency, float DeltaTime)
	{
		const float Alpha = 1.0f - FMath::Exp(-UE_TWO_PI * Frequency * DeltaTime);
		return FMath::Lerp(Current, Target, Alpha);
	}
}

UKochTrueFirstPersonComponent::UKochTrueFirstPersonComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// BEFORE the body animates (prerequisite set in SetupBodyAndCamera): the camera is placed from last frame's head, so
	// the arm IK this frame aims at exactly the gun the player will see. Placing it after the animation left the hands a
	// frame behind the gun whenever the view moved (hands sinking into the gun while looking around).
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	Appearance = TSoftObjectPtr<UKochHeroAppearance>(FSoftObjectPath(TEXT("/Game/KochSimulator/Characters/Hero/DA_Hero.DA_Hero")));
	auto Montage = [](const TCHAR* Path) { return TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(Path)); };
	AuthoredArmsMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/FirstPersonRifleAnimations/Hands/Male/SKM_FirstPersonHand_Male.SKM_FirstPersonHand_Male")));
	AuthoredArmsAnim = TSoftClassPtr<UAnimInstance>(FSoftObjectPath(TEXT("/Game/FirstPersonRifleAnimations/Demo/FirstPersonArms/Animations/FirstPerson_AnimBP.FirstPerson_AnimBP_C")));
	AuthoredGlovesMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/FirstPersonRifleAnimations/Hands/Male/SKM_GlovesHalf_Male.SKM_GlovesHalf_Male")));
	SleeveMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/KochSimulator/Characters/Hero/MI_Hero_Jacket.MI_Hero_Jacket")));
	AuthoredGunMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/FirstPersonRifleAnimations/Meshes/Weapon/SKM_Weapon_Full.SKM_Weapon_Full")));
	AuthoredGunAnim = TSoftClassPtr<UAnimInstance>(FSoftObjectPath(TEXT("/Game/FirstPersonRifleAnimations/Animations/Weapons/ABP_Weapon_Rifle.ABP_Weapon_Rifle_C")));
	ArmsDraw = Montage(TEXT("/Game/FirstPersonRifleAnimations/Animations/AM_Rifle_Draw_Montage.AM_Rifle_Draw_Montage"));
	ArmsHolster = Montage(TEXT("/Game/FirstPersonRifleAnimations/Animations/AM_Rifle_Holster_Montage.AM_Rifle_Holster_Montage"));
	ArmsFire = Montage(TEXT("/Game/FirstPersonRifleAnimations/Animations/AM_Rifle_Fire_Montage.AM_Rifle_Fire_Montage"));
	ArmsFireAimed = Montage(TEXT("/Game/FirstPersonRifleAnimations/Animations/AM_Rifle_ADS_Fire_Montage.AM_Rifle_ADS_Fire_Montage"));
	ArmsReload = Montage(TEXT("/Game/FirstPersonRifleAnimations/Animations/AM_Rifle_Reload_Montage.AM_Rifle_Reload_Montage"));
	ArmsReloadEmpty = Montage(TEXT("/Game/FirstPersonRifleAnimations/Animations/AM_Rifle_Reload_Empty_Montage.AM_Rifle_Reload_Empty_Montage"));
	GunFire = Montage(TEXT("/Game/FirstPersonRifleAnimations/Animations/Weapons/AM_Weapon_Rifle_Fire_Montage.AM_Weapon_Rifle_Fire_Montage"));
	GunReload = Montage(TEXT("/Game/FirstPersonRifleAnimations/Animations/Weapons/AM_Weapon_Rifle_Reload_Montage.AM_Weapon_Rifle_Reload_Montage"));
	GunReloadEmpty = Montage(TEXT("/Game/FirstPersonRifleAnimations/Animations/Weapons/AM_Weapon_Rifle_Reload_Empty_Montage.AM_Weapon_Rifle_Reload_Empty_Montage"));
}

void UKochTrueFirstPersonComponent::OnRegister()
{
	Super::OnRegister();
	const UWorld* World = GetWorld();
	if (!bActive && World && World->IsGameWorld() && CVarKochTrueFirstPerson.GetValueOnGameThread() != 0)
	{
		SetupBodyAndCamera();
	}
}

void UKochTrueFirstPersonComponent::SetupBodyAndCamera()
{
	AKochSimulatorCharacter* Owner = Cast<AKochSimulatorCharacter>(GetOwner());
	LoadedAppearance = Appearance.LoadSynchronous();
	USkeletalMesh* BodyAsset = LoadedAppearance ? LoadedAppearance->BodyMesh.LoadSynchronous() : nullptr;
	if (!Owner || !BodyAsset || !Owner->GetMesh() || !Owner->GetFirstPersonMesh() || !Owner->GetFirstPersonCameraComponent())
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("True first person off: hero appearance %s or its body mesh is missing (run Scripts/Unreal/story/setup_hero_true_fp.py)."),
			*Appearance.ToString());
		return;
	}
	Character = Owner;
	Body = Owner->GetMesh();
	ArmRig = Owner->GetFirstPersonMesh();
	Camera = Owner->GetFirstPersonCameraComponent();

	// the body: seen by the player, rendered in world space like everything else, always posed (the camera reads its head)
	Body->SetSkeletalMeshAsset(BodyAsset);
	if (LoadedAppearance->UnarmedAnimClass)
	{
		// before AShooterCharacter::BeginPlay caches it as the holstered anim class
		Body->SetAnimInstanceClass(LoadedAppearance->UnarmedAnimClass);
	}
	Body->SetOwnerNoSee(false);
	Body->FirstPersonPrimitiveType = EFirstPersonPrimitiveType::None;
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Body->MarkRenderStateDirty();

	// the template arm rig: invisible stand-in that still plays (and reports) the weapon code's montages
	ArmRig->SetVisibility(false, false);
	ArmRig->SetCastShadow(false);
	ArmRig->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickMontagesWhenNotRendered;
	ArmRig->OnAnimInitialized.AddUniqueDynamic(this, &UKochTrueFirstPersonComponent::BindRigMontages);

	// camera rig at the eyes; the camera keeps the control rotation (level horizon) and sits at the rig's origin
	CameraRig = NewObject<USceneComponent>(Owner, TEXT("TrueFirstPersonCameraRig"));
	CameraRig->SetupAttachment(Owner->GetRootComponent());
	CameraRig->SetRelativeLocation(FVector(0.0, 0.0, Owner->BaseEyeHeight));
	CameraRig->RegisterComponent();
	Camera->AttachToComponent(CameraRig, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	Camera->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	Camera->bUsePawnControlRotation = true;
	// the weapon is in the body's hands now: first-person FOV and scale would detach it from them
	Camera->bEnableFirstPersonFieldOfView = false;
	Camera->bEnableFirstPersonScale = false;

	WeaponPivot = NewObject<USceneComponent>(Owner, TEXT("TrueFirstPersonWeaponPivot"));
	WeaponPivot->SetupAttachment(Camera);
	WeaponPivot->RegisterComponent();

	Body->PrimaryComponentTick.AddPrerequisite(this, PrimaryComponentTick);
	bActive = true;
	SetComponentTickEnabled(true);
}

void UKochTrueFirstPersonComponent::BeginPlay()
{
	Super::BeginPlay();
	if (bActive)
	{
		AddBodyParts();
		BindRigMontages();
		AdoptRigAttachments();
		Inventory = GetOwner()->FindComponentByClass<UKochInventoryComponent>();
		ViewMotion = GetOwner()->FindComponentByClass<UKochViewMotionComponent>();
		bAuthoredActive = CVarKochWeaponHold.GetValueOnGameThread() != 0 && SetupAuthoredArms();
		if (ViewMotion && CVarKochWeaponHold.GetValueOnGameThread() != 0)
		{
			ViewMotion->SetHoldPivot(WeaponPivot);
			// the pivot's pose too must be this frame's when the arms reach for it
			ViewMotion->SetTickGroup(TG_PrePhysics);
			Body->PrimaryComponentTick.AddPrerequisite(ViewMotion, ViewMotion->PrimaryComponentTick);
		}
	}
}

void UKochTrueFirstPersonComponent::AddBodyParts()
{
	AActor* Owner = GetOwner();
	auto MakeFollower = [this, Owner](USkeletalMesh* Mesh, const TCHAR* Name) -> USkeletalMeshComponent*
	{
		USkeletalMeshComponent* Part = NewObject<USkeletalMeshComponent>(Owner, Name);
		Part->SetupAttachment(Body);
		Part->SetSkeletalMeshAsset(Mesh);
		Part->SetLeaderPoseComponent(Body);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->RegisterComponent();
		return Part;
	};

	// the head is never in view (the camera is inside it) but its shadow and reflections are
	if (USkeletalMesh* FaceAsset = LoadedAppearance->FaceMesh.LoadSynchronous())
	{
		USkeletalMeshComponent* Face = MakeFollower(FaceAsset, TEXT("HeroFace"));
		Face->SetOwnerNoSee(true);
		Face->FirstPersonPrimitiveType = EFirstPersonPrimitiveType::WorldSpaceRepresentation;
	}

	int32 PartIndex = 0;
	for (const FKochHeroPart& Part : LoadedAppearance->Outfit)
	{
		USkeletalMesh* PartAsset = Part.Mesh.LoadSynchronous();
		if (!PartAsset)
		{
			continue;
		}
		USkeletalMeshComponent* Piece = MakeFollower(PartAsset, *FString::Printf(TEXT("HeroOutfit%d"), PartIndex++));
		OutfitParts.Add(Piece);
		for (int32 Slot = 0; Slot < Part.Materials.Num(); ++Slot)
		{
			if (UMaterialInterface* Material = Part.Materials[Slot].LoadSynchronous())
			{
				Piece->SetMaterial(Slot, Material);
			}
		}
	}

	if (UStaticMesh* WatchAsset = LoadedAppearance->WatchMesh.LoadSynchronous())
	{
		// placed on the first animated frame (PlaceWatch): the wrist's frame is measured on the posed skeleton
		Watch = NewObject<UStaticMeshComponent>(Owner, TEXT("HeroWatch"));
		Watch->SetupAttachment(Body, LoadedAppearance->WatchSocket);
		Watch->SetStaticMesh(WatchAsset);
		Watch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Watch->SetCastShadow(false);
		Watch->SetVisibility(false);
		Watch->RegisterComponent();
	}
}

void UKochTrueFirstPersonComponent::PlaceWatch()
{
	static const FName HandBone(TEXT("hand_l"));
	static const FName ElbowBone(TEXT("lowerarm_l"));
	static const FName TwistBone(TEXT("lowerarm_twist_01_l"));
	static const FName KnuckleBone(TEXT("middle_01_l"));
	static const FName IndexBone(TEXT("index_01_l"));
	static const FName PinkyBone(TEXT("pinky_01_l"));
	bWatchPlaced = true;
	for (const FName Bone : { HandBone, ElbowBone, KnuckleBone, IndexBone, PinkyBone })
	{
		if (Body->GetBoneIndex(Bone) == INDEX_NONE)
		{
			return; // not a MetaHuman-style hand: no watch rather than a floating one
		}
	}
	// the watch mesh: strap round its X axis, dial on +Z (Scripts/Blender/make_hero_watch.py); the wrist frame: X down the
	// forearm to the hand, Z out of the back of the hand (left palm normal = across x fingers, so the back is the opposite)
	const FVector Wrist = Body->GetSocketLocation(HandBone);
	const FVector Along = Wrist - Body->GetSocketLocation(ElbowBone);
	const FVector Fingers = Body->GetSocketLocation(KnuckleBone) - Wrist;
	const FVector Across = Body->GetSocketLocation(IndexBone) - Body->GetSocketLocation(PinkyBone);
	const FVector Back = -FVector::CrossProduct(Across, Fingers);
	const FTransform WristFrame(FRotationMatrix::MakeFromXZ(Along, Back).ToQuat(), Wrist);
	Watch->SetWorldTransform(LoadedAppearance->WatchTransform * WristFrame);
	// the distal twist bone turns with the forearm the way a watch does
	Watch->AttachToComponent(Body, FAttachmentTransformRules::KeepWorldTransform, Body->GetBoneIndex(TwistBone) != INDEX_NONE ? TwistBone : ElbowBone);
	Watch->SetVisibility(true);
}

void UKochTrueFirstPersonComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bActive || !Body || !ArmRig)
	{
		return;
	}
	AdoptRigAttachments();
	UpdateHeldGun();
	if (Watch && !bWatchPlaced)
	{
		PlaceWatch();
	}
	if (bAuthoredActive)
	{
		UpdateAuthoredArms();
	}
	else
	{
		BakeGrip();
	}
	if (ArmRig->IsVisible())
	{
		ArmRig->SetVisibility(false, false); // weapon code may show the rig again on equip
	}
	UpdateCamera(DeltaTime);
}

void UKochTrueFirstPersonComponent::AdoptRigAttachments()
{
	if (!ArmRig || ArmRig->GetAttachChildren().IsEmpty())
	{
		return;
	}
	// the weapon code snaps its first-person meshes to the rig's grip socket; the body carries a socket of the same name
	const FAttachmentTransformRules Rules(EAttachmentRule::SnapToTarget, false);
	const TArray<TObjectPtr<USceneComponent>> Children = ArmRig->GetAttachChildren();
	for (USceneComponent* Child : Children)
	{
		if (Child && Child != CameraRig && Child != Camera)
		{
			const FName Socket = Child->GetAttachSocketName();
			Child->AttachToComponent(Body, Rules, Body->DoesSocketExist(Socket) ? Socket : NAME_None);
		}
	}
}

void UKochTrueFirstPersonComponent::UpdateHeldGun()
{
	AShooterWeapon* Weapon = Inventory ? Inventory->GetHeldWeapon() : nullptr;
	USkeletalMeshComponent* Gun = Weapon && ViewMotion && CVarKochWeaponHold.GetValueOnGameThread() != 0 ? Weapon->GetGameplayMesh() : nullptr;

	// switched, holstered or dropped: if the weapon code has not taken it elsewhere, it goes back into the hand
	USkeletalMeshComponent* Previous = HeldGun.Get();
	if (Previous && Previous != Gun)
	{
		if (Previous->GetAttachParent() == WeaponPivot)
		{
			Previous->AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, HeldGunSocket);
		}
		HeldGun = nullptr;
		BakedLeft = KochGrip::FBakedHand();
		BakedRight = KochGrip::FBakedHand();
		++BakeVersion;
	}
	if (!Gun || Gun == HeldGun.Get() || Gun->GetAttachParent() != Body)
	{
		return;
	}

	// only a gun the weapon code put in the right hand (not one slung on the back)
	const USkeletalMesh* BodyAsset = Body->GetSkeletalMeshAsset();
	const USkeletalMeshSocket* Socket = BodyAsset ? BodyAsset->FindSocket(Gun->GetAttachSocketName()) : nullptr;
	if (!Socket || Socket->BoneName != TrueFpHandBone)
	{
		return;
	}
	HeldGunSocket = Gun->GetAttachSocketName();
	GunRelHand = Gun->GetRelativeTransform() * Socket->GetSocketLocalTransform();

	// onto the pivot: rotate so the muzzle's X is the pivot's X, then shift so the sight is on the pivot's origin
	Gun->AttachToComponent(WeaponPivot, FAttachmentTransformRules::KeepWorldTransform);
	const FQuat Delta = WeaponPivot->GetComponentQuat() * Weapon->GetMuzzleTransform().GetRotation().Inverse();
	const FVector SightFromGun = Weapon->GetSightLocation() - Gun->GetComponentLocation();
	Gun->SetWorldLocationAndRotation(WeaponPivot->GetComponentLocation() - Delta.RotateVector(SightFromGun), Delta * Gun->GetComponentQuat());
	HeldGun = Gun;
	HeldWeapon = Weapon;
	KochGrip::GatherTriangles(Gun, GunTriangles);
	bGripBaked = false;
	GunAdoptedTime = GetWorld()->GetTimeSeconds();
}

void UKochTrueFirstPersonComponent::BakeGrip()
{
	constexpr double SettleSeconds = 0.4; // the arm IK has blended fully onto a freshly drawn gun by then
	const AShooterWeapon* Weapon = HeldWeapon.Get();
	if (bGripBaked || !HeldGun.IsValid() || !Weapon || !Inventory || Weapon->IsReloading()
		|| Inventory->GetHandsState() != EKochHandsState::Ready || GetWorld()->GetTimeSeconds() - GunAdoptedTime < SettleSeconds)
	{
		return;
	}
	bGripBaked = true;
	FKochGunHold Hold;
	if (GunTriangles.IsEmpty() || !GetArmIKTargets(Hold))
	{
		return; // no readable model: the cylinder wrap from the weapon data stays
	}
	KochGrip::BakeHand(*Body, Hold.GunWorld, Hold.Forward, GunTriangles, TEXT("l"), BakedLeft);
	KochGrip::BakeHand(*Body, Hold.GunWorld, Hold.Forward, GunTriangles, TEXT("r"), BakedRight);
	++BakeVersion;
	UE_LOG(LogKochSimulator, Log, TEXT("Grip bake %s: %d triangles; left palm %s:%s; right palm %s:%s"), *Weapon->GetName(), GunTriangles.Boxes.Num(),
		*BakedLeft.PalmOffset.ToCompactString(), *BakedLeft.Report, *BakedRight.PalmOffset.ToCompactString(), *BakedRight.Report);
}

bool UKochTrueFirstPersonComponent::GetArmIKTargets(FKochGunHold& Out) const
{
	const USkeletalMeshComponent* Gun = HeldGun.Get();
	const AShooterWeapon* Weapon = HeldWeapon.Get();
	const ACharacter* Owner = Character.Get();
	if (!Gun || !Weapon || !Owner || !ViewMotion || Gun->GetAttachParent() != WeaponPivot)
	{
		return false;
	}
	const FTransform& GunNow = Gun->GetComponentTransform();
	const FQuat Muzzle = Weapon->GetMuzzleTransform().GetRotation();
	Out.LeftGrip = GunNow.InverseTransformPosition(Weapon->GetLeftHandIKTransform().GetLocation());
	Out.Forward = GunNow.InverseTransformVectorNoScale(Muzzle.GetForwardVector());
	Out.Up = GunNow.InverseTransformVectorNoScale(Muzzle.GetUpVector());
	Out.ReloadProgress = Weapon->GetReloadProgress();
	if (bAuthoredOnGun)
	{
		Out.bAuthored = true;
		const FTransform ViewNow(Owner->GetControlRotation(), Camera->GetComponentLocation());
		Out.AuthoredHandR = AuthoredHandRInView * ViewNow;
		Out.AuthoredHandL = AuthoredHandLInView * ViewNow;
		Out.AuthoredFingerBones = &AuthoredFingerBones;
		Out.AuthoredFingers = &AuthoredFingers;
	}
	Out.LeftBake = BakedLeft.bValid ? &BakedLeft : nullptr;
	Out.RightBake = BakedRight.bValid ? &BakedRight : nullptr;
	Out.BakeVersion = BakeVersion;
	const UKochWeaponData* Data = Weapon->GetWeaponData();
	Out.bRightGrip = Data && !Data->Grip.RightKnuckle.IsZero();
	Out.RightGrip = Out.bRightGrip ? Data->Grip.RightKnuckle : FVector::ZeroVector;
	if (Data)
	{
		Out.HandguardCentre = Data->Grip.HandguardCentre;
		Out.HandguardRadius = Data->Grip.HandguardRadius;
		Out.PistolGripCentre = Data->Grip.PistolGripCentre;
		Out.PistolGripAxis = Data->Grip.PistolGripAxis.GetSafeNormal();
		Out.PistolGripRadius = Data->Grip.PistolGripRadius;
		Out.TriggerPoint = Data->Grip.TriggerPoint;
	}
	// the camera component still has last frame's rotation here; the view this frame will use is the control rotation
	const FTransform View(Owner->GetControlRotation(), Camera->GetComponentLocation());
	Out.GunWorld = Gun->GetRelativeTransform() * ViewMotion->GetHoldPose() * View;
	Out.GunRelHand = GunRelHand;
	return true;
}

bool UKochTrueFirstPersonComponent::SetupAuthoredArms()
{
	if (CVarKochAuthoredArms.GetValueOnGameThread() == 0)
	{
		return false;
	}
	USkeletalMesh* ArmsAsset = AuthoredArmsMesh.LoadSynchronous();
	UClass* ArmsAnimClass = AuthoredArmsAnim.LoadSynchronous();
	USkeletalMesh* GunAsset = AuthoredGunMesh.LoadSynchronous();
	if (!ArmsAsset || !ArmsAnimClass || !GunAsset || !Camera || !WeaponPivot)
	{
		UE_LOG(LogKochSimulator, Log, TEXT("Authored arms off: first-person rifle pack not installed (/Game/FirstPersonRifleAnimations)"));
		return false;
	}
	AActor* Owner = GetOwner();
	// the reference arms: never drawn, always animated, before this component reads them each frame
	AuthoredArms = NewObject<USkeletalMeshComponent>(Owner, TEXT("AuthoredReferenceArms"));
	AuthoredArms->SetupAttachment(Camera);
	AuthoredArms->SetRelativeTransform(AuthoredArmsInCamera);
	AuthoredArms->SetSkeletalMeshAsset(ArmsAsset);
	AuthoredArms->SetAnimInstanceClass(ArmsAnimClass);
	AuthoredArms->SetVisibility(false);
	AuthoredArms->SetCastShadow(false);
	AuthoredArms->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	AuthoredArms->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	if (UMaterialInterface* Sleeve = SleeveMaterial.LoadSynchronous())
	{
		AuthoredArms->SetMaterial(0, Sleeve);
	}
	AuthoredArms->RegisterComponent();
	AddTickPrerequisiteComponent(AuthoredArms);

	if (USkeletalMesh* GlovesAsset = AuthoredGlovesMesh.LoadSynchronous())
	{
		AuthoredGloves = NewObject<USkeletalMeshComponent>(Owner, TEXT("AuthoredGloves"));
		AuthoredGloves->SetupAttachment(AuthoredArms);
		AuthoredGloves->SetSkeletalMeshAsset(GlovesAsset);
		AuthoredGloves->SetLeaderPoseComponent(AuthoredArms);
		AuthoredGloves->SetVisibility(false);
		AuthoredGloves->SetCastShadow(false);
		AuthoredGloves->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		AuthoredGloves->RegisterComponent();
	}

	// the rifle the player sees: the pack's rigged AK on the pivot, its sight line on the pivot's axis
	AuthoredGun = NewObject<USkeletalMeshComponent>(Owner, TEXT("AuthoredGun"));
	AuthoredGun->SetupAttachment(WeaponPivot);
	AuthoredGun->SetRelativeTransform(AuthoredPivotInGun.Inverse());
	AuthoredGun->SetSkeletalMeshAsset(GunAsset);
	if (UClass* GunAnimClass = AuthoredGunAnim.LoadSynchronous())
	{
		AuthoredGun->SetAnimInstanceClass(GunAnimClass);
	}
	AuthoredGun->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	AuthoredGun->SetVisibility(false);
	AuthoredGun->RegisterComponent();

	for (const TCHAR* Side : { TEXT("r"), TEXT("l") })
	{
		for (const TCHAR* Digit : AuthoredDigits)
		{
			for (int32 Joint = 1; Joint <= 3; ++Joint)
			{
				const FName Bone(*FString::Printf(TEXT("%s_0%d_%s"), Digit, Joint, Side));
				if (AuthoredArms->GetBoneIndex(Bone) != INDEX_NONE)
				{
					AuthoredFingerBones.Add(Bone);
				}
			}
		}
	}
	AuthoredFingers.SetNum(AuthoredFingerBones.Num());
	return true;
}

void UKochTrueFirstPersonComponent::ShowAuthoredArms(bool bShow)
{
	static const FName Arms[] = { FName(TEXT("upperarm_l")), FName(TEXT("upperarm_r")) };
	AuthoredArms->SetVisibility(bShow);
	if (AuthoredGloves)
	{
		AuthoredGloves->SetVisibility(bShow);
	}
	// the body's arms (and every outfit sleeve on them) go while the authored arms hold the gun; shadows lose the arms too
	auto HideArms = [&](USkinnedMeshComponent* Mesh)
	{
		for (const FName Bone : Arms)
		{
			if (Mesh && Mesh->GetBoneIndex(Bone) != INDEX_NONE)
			{
				bShow ? Mesh->HideBoneByName(Bone, PBO_None) : Mesh->UnHideBoneByName(Bone);
			}
		}
	};
	HideArms(Body);
	for (USkeletalMeshComponent* Part : OutfitParts)
	{
		HideArms(Part);
	}
	if (Watch)
	{
		Watch->SetVisibility(!bShow && bWatchPlaced);
	}
}

void UKochTrueFirstPersonComponent::PlayAuthored(USkeletalMeshComponent* Mesh, const TSoftObjectPtr<UAnimMontage>& Montage, float Seconds)
{
	UAnimInstance* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
	UAnimMontage* Asset = Montage.LoadSynchronous();
	if (!Anim || !Asset)
	{
		return;
	}
	const float Length = Asset->GetPlayLength();
	Anim->Montage_Play(Asset, Seconds > 0.0f && Length > 0.0f ? Length / Seconds : 1.0f);
}

void UKochTrueFirstPersonComponent::NotifyFired()
{
	if (!bAuthoredOnGun)
	{
		return;
	}
	const UKochStanceComponent* Stance = GetOwner()->FindComponentByClass<UKochStanceComponent>();
	PlayAuthored(AuthoredArms, Stance && Stance->IsAiming() ? ArmsFireAimed : ArmsFire);
	PlayAuthored(AuthoredGun, GunFire);
}

void UKochTrueFirstPersonComponent::UpdateAuthoredArms()
{
	AShooterWeapon* Weapon = HeldWeapon.Get();
	USkeletalMeshComponent* Gun = HeldGun.Get();
	const bool bOnGun = Weapon && Gun && Gun->GetAttachParent() == WeaponPivot && AuthoredArms && AuthoredGun;

	// the pack's AK is drawn instead of the gun's own static model while the gun is on the pivot
	if (bOnGun != bAuthoredOnGun)
	{
		bAuthoredOnGun = bOnGun;
		AuthoredGun->SetVisibility(bOnGun);
		ShowAuthoredArms(bOnGun);
		if (Gun)
		{
			for (USceneComponent* Child : Gun->GetAttachChildren())
			{
				if (Cast<UStaticMeshComponent>(Child))
				{
					Child->SetVisibility(!bOnGun);
				}
			}
		}
		if (!bOnGun && ViewMotion)
		{
			ViewMotion->SetExternalHoldPose(nullptr);
		}
	}
	if (!bOnGun)
	{
		bWasReloading = false;
		LastHandsState = Inventory ? static_cast<uint8>(Inventory->GetHandsState()) : 0;
		return;
	}

	// state the clips follow: aiming (the graph's ADS flag; its Speed comes from the pawn), draw / holster, reload
	const UKochStanceComponent* Stance = GetOwner()->FindComponentByClass<UKochStanceComponent>();
	if (UAnimInstance* ArmsAnim = AuthoredArms->GetAnimInstance())
	{
		static const FName AdsName(TEXT("ADS"));
		if (FBoolProperty* Ads = FindFProperty<FBoolProperty>(ArmsAnim->GetClass(), AdsName))
		{
			Ads->SetPropertyValue_InContainer(ArmsAnim, Stance && Stance->IsAiming());
		}
	}
	const EKochHandsState HandsState = Inventory->GetHandsState();
	if (static_cast<uint8>(HandsState) != LastHandsState)
	{
		if (HandsState == EKochHandsState::Drawing)
		{
			PlayAuthored(AuthoredArms, ArmsDraw, Weapon->GetDrawTime());
		}
		else if (HandsState == EKochHandsState::Holstering)
		{
			PlayAuthored(AuthoredArms, ArmsHolster, Weapon->GetHolsterTime());
		}
		LastHandsState = static_cast<uint8>(HandsState);
	}
	const bool bReloading = Weapon->IsReloading();
	if (bReloading && !bWasReloading)
	{
		const UKochWeaponData* Data = Weapon->GetWeaponData();
		const float Seconds = Data ? Data->ReloadTime : 0.0f;
		const bool bEmpty = Weapon->GetBulletCount() == 0;
		PlayAuthored(AuthoredArms, bEmpty ? ArmsReloadEmpty : ArmsReload, Seconds);
		PlayAuthored(AuthoredGun, bEmpty ? GunReloadEmpty : GunReload, Seconds);
	}
	bWasReloading = bReloading;

	// this frame's authored pose (the reference arms ticked first): rifle -> pivot, hands and fingers -> the body's IK
	const FTransform HandR = AuthoredArms->GetSocketTransform(TrueFpHandBone, RTS_Component);
	const FTransform HandL = AuthoredArms->GetSocketTransform(TrueFpHandBoneL, RTS_Component);
	const FTransform ArmsInView = AuthoredArms->GetRelativeTransform();
	const FTransform GunInView = AuthoredGunOnHand * HandR * ArmsInView;
	if (ViewMotion)
	{
		const FTransform PivotInView = AuthoredPivotInGun * GunInView;
		ViewMotion->SetExternalHoldPose(&PivotInView);
	}
	AuthoredHandRInView = HandR * ArmsInView;
	AuthoredHandLInView = HandL * ArmsInView;
	for (int32 I = 0; I < AuthoredFingerBones.Num(); ++I)
	{
		const FName Bone = AuthoredFingerBones[I];
		const FTransform& Hand = Bone.ToString().EndsWith(TEXT("_l")) ? HandL : HandR;
		AuthoredFingers[I] = AuthoredArms->GetSocketTransform(Bone, RTS_Component).GetRelativeTransform(Hand);
	}
}

void UKochTrueFirstPersonComponent::BindRigMontages()
{
	UAnimInstance* RigAnim = ArmRig ? ArmRig->GetAnimInstance() : nullptr;
	if (RigAnim && RigAnim != BoundRigAnim.Get())
	{
		RigAnim->OnMontageStarted.AddUniqueDynamic(this, &UKochTrueFirstPersonComponent::HandleRigMontageStarted);
		BoundRigAnim = RigAnim;
	}
}

void UKochTrueFirstPersonComponent::HandleRigMontageStarted(UAnimMontage* Montage)
{
	UAnimInstance* RigAnim = BoundRigAnim.Get();
	UAnimInstance* BodyAnim = Body ? Body->GetAnimInstance() : nullptr;
	if (!Montage || !RigAnim || !BodyAnim || !LoadedAppearance)
	{
		return;
	}
	// a gun on the camera pivot is drawn and holstered by the pivot (UKochViewMotionComponent) with both hands on it:
	// the clip's reach for the guitar case would pull the arms off the gun
	if (ViewMotion && Inventory && Inventory->GetHeldWeapon() && CVarKochWeaponHold.GetValueOnGameThread() != 0
		&& (Inventory->GetHandsState() == EKochHandsState::Drawing || Inventory->GetHandsState() == EKochHandsState::Holstering))
	{
		return;
	}
	const float Rate = RigAnim->Montage_GetPlayRate(Montage);
	const float SourceSeconds = Montage->GetPlayLength() / FMath::Max(Montage->RateScale, UE_KINDA_SMALL_NUMBER);

	for (const FKochMontageRemap& Remap : LoadedAppearance->MontageRemaps)
	{
		if (Remap.Source != Montage)
		{
			continue;
		}
		if (Remap.Target)
		{
			// same duration as the arm montage, so the body's reload ends with the gameplay reload
			const float TargetSeconds = Remap.Target->GetPlayLength() / FMath::Max(Remap.Target->RateScale, UE_KINDA_SMALL_NUMBER);
			const float BodyRate = Remap.bMatchLength && SourceSeconds > UE_KINDA_SMALL_NUMBER ? Rate * TargetSeconds / SourceSeconds : Rate;
			BodyAnim->Montage_Play(Remap.Target, BodyRate, EMontagePlayReturnType::MontageLength, BodyRate < 0.0f ? Remap.Target->GetPlayLength() : 0.0f);
		}
		return;
	}

	// no entry: the same clip on the body's upper-body slot (the arm montages are built from the same mannequin clips)
	if (Montage->SlotAnimTracks.Num() == 1 && Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() == 1)
	{
		UAnimSequenceBase* Clip = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference();
		if (Clip)
		{
			const float ClipRate = Rate * Montage->RateScale;
			BodyAnim->PlaySlotAnimationAsDynamicMontage(Clip, LoadedAppearance->UpperBodySlot, TrueFpBlendIn, TrueFpBlendOut, ClipRate, 1, -1.0f,
				ClipRate < 0.0f ? Clip->GetPlayLength() : 0.0f);
		}
	}
}

void UKochTrueFirstPersonComponent::UpdateCamera(float DeltaTime)
{
	const ACharacter* Owner = Character.Get();
	if (!Owner || !CameraRig || !LoadedAppearance)
	{
		return;
	}
	// eye = head bone + offset in view space without roll; tracked relative to the capsule's base (not its centre, which
	// drops by the height change when crouching while the feet stay put) so walking speed and crouching are not "bob"
	const FRotator Control = Owner->GetControlRotation();
	const FVector Eye = Body->GetSocketLocation(LoadedAppearance->HeadBone) + FRotator(Control.Pitch, Control.Yaw, 0.0).RotateVector(LoadedAppearance->EyeOffset);
	const UCapsuleComponent* Capsule = Owner->GetCapsuleComponent();
	FVector Root = Owner->GetActorLocation();
	Root.Z -= Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.0;
	const FVector Relative = Eye - Root;

	// a kerb or stair step lifts the capsule (and the body) in one frame: the view's base height follows on a filter
	const UCharacterMovementComponent* Movement = Owner->GetCharacterMovement();
	const bool bResetEye = !bHasEye || FVector::DistSquared(Relative, SlowEye) > FMath::Square(TrueFpTeleportDistance);
	if (bResetEye || !Movement || !Movement->IsMovingOnGround())
	{
		BaseZ = Root.Z;
	}
	else
	{
		const double Alpha = 1.0 - FMath::Exp(-UE_TWO_PI * TrueFpStepFrequency * DeltaTime);
		BaseZ = FMath::Clamp(FMath::Lerp(BaseZ, Root.Z, Alpha), Root.Z - TrueFpMaxStepLag, Root.Z + TrueFpMaxStepLag);
	}
	Root.Z = BaseZ;

	if (bResetEye)
	{
		SlowEye = Relative;
		FastEye = Relative;
		bHasEye = true;
	}
	// slow layer: posture (crouch, lean, landing); fast layer: the step bob, of which only BobKeep reaches the eyes
	SlowEye = TrueFpLowPass(SlowEye, Relative, LoadedAppearance->PostureFrequency, DeltaTime);
	FastEye = TrueFpLowPass(FastEye, Relative, LoadedAppearance->BobFrequency, DeltaTime);
	CameraRig->SetWorldLocation(Root + SlowEye + (FastEye - SlowEye) * LoadedAppearance->BobKeep);
}
