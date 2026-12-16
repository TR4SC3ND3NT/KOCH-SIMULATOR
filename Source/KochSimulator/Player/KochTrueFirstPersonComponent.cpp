// See KochTrueFirstPersonComponent.h.

#include "Player/KochTrueFirstPersonComponent.h"
#include "Player/KochHeroAppearance.h"
#include "Player/KochViewMotionComponent.h"
#include "Player/KochItemArmsAnimInstance.h"
#include "Combat/KochHandItem.h"
#include "Weapons/KochThrowable.h"
#include "Weapons/KochGuitarCaseComponent.h"
#include "Weapons/KochInventoryComponent.h"
#include "Variant_Shooter/Weapons/ShooterWeapon.h"
#include "Weapons/KochWeaponData.h"
#include "Engine/SkeletalMeshSocket.h"
#if WITH_EDITORONLY_DATA
#include "Engine/Blueprint.h"
#endif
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
	AuthoredWeaponData = TSoftObjectPtr<UKochWeaponData>(FSoftObjectPath(TEXT("/Game/KochSimulator/Weapons/Data/DA_Weapon_AK.DA_Weapon_AK")));
	ItemArmsPose = TSoftObjectPtr<UAnimSequenceBase>(FSoftObjectPath(TEXT("/Game/FirstPersonRifleAnimations/Animations/AS_Rifle_Idle_Pose.AS_Rifle_Idle_Pose")));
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
		UpdateItemArms();
		UpdateItemGun();
		UpdateThrowArms();
		UpdateCaseArms();
		ApplyArms();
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
#if WITH_EDITORONLY_DATA
	// a graph that does not compile (pack files missing from a clone) poses nothing and the gun would leave the view
	if (const UBlueprint* ArmsBlueprint = Cast<UBlueprint>(ArmsAnimClass->ClassGeneratedBy); ArmsBlueprint && ArmsBlueprint->Status == BS_Error)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Authored arms off: %s has compile errors; using the procedural hold"), *ArmsBlueprint->GetName());
		return false;
	}
#endif
	AActor* Owner = GetOwner();
	// the gun arms: always animated (this component reads their pose for the rifle even while they are hidden), before
	// this component each frame
	AuthoredArms = CreateArms(TEXT("AuthoredReferenceArms"), ArmsAsset, ArmsAnimClass, AuthoredGloves);
	AuthoredArms->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	AddTickPrerequisiteComponent(AuthoredArms);

	// the knife / spray arms: after this component, which hands them the item (a pose computed without it would show for
	// a frame on the draw); cheap while hidden (one-frame base pose, no IK)
	ItemArms = CreateArms(TEXT("ItemArms"), ArmsAsset, UKochItemArmsAnimInstance::StaticClass(), ItemGloves);
	ItemArms->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	ItemArms->PrimaryComponentTick.AddPrerequisite(this, PrimaryComponentTick);
	if (UKochItemArmsAnimInstance* ItemAnim = Cast<UKochItemArmsAnimInstance>(ItemArms->GetAnimInstance()))
	{
		ItemAnim->BasePose = ItemArmsPose.LoadSynchronous();
	}
	ThrowGrenade = NewObject<UStaticMeshComponent>(Owner, TEXT("ThrowGrenade"));
	ThrowGrenade->SetupAttachment(Camera);
	ThrowGrenade->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ThrowGrenade->SetCastShadow(false);
	ThrowGrenade->SetVisibility(false);
	ThrowGrenade->RegisterComponent();
	CaseView = NewObject<UStaticMeshComponent>(Owner, TEXT("CaseView"));
	CaseView->SetupAttachment(Camera);
	CaseView->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CaseView->SetCastShadow(false);
	CaseView->SetVisibility(false);
	CaseView->RegisterComponent();
	if (UKochItemArmsAnimInstance* ItemAnim = Cast<UKochItemArmsAnimInstance>(ItemArms->GetAnimInstance()))
	{
		ItemAnim->RifleOnHand = AuthoredGunOnHand;
		ItemAnim->RifleBore = AuthoredPivotInGun;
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

USkeletalMeshComponent* UKochTrueFirstPersonComponent::CreateArms(const TCHAR* Name, USkeletalMesh* ArmsAsset, UClass* AnimClass, TObjectPtr<USkeletalMeshComponent>& OutGloves)
{
	AActor* Owner = GetOwner();
	USkeletalMeshComponent* Arms = NewObject<USkeletalMeshComponent>(Owner, Name);
	Arms->SetupAttachment(Camera);
	Arms->SetRelativeTransform(AuthoredArmsInCamera);
	Arms->SetSkeletalMeshAsset(ArmsAsset);
	Arms->SetAnimInstanceClass(AnimClass);
	Arms->SetVisibility(false);
	Arms->SetCastShadow(false);
	Arms->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (UMaterialInterface* Sleeve = SleeveMaterial.LoadSynchronous())
	{
		Arms->SetMaterial(0, Sleeve);
	}
	Arms->RegisterComponent();

	// the arms mesh is forearms only: the hands are the glove mesh, following the arms' pose (as in the pack's demo)
	if (USkeletalMesh* GlovesAsset = AuthoredGlovesMesh.LoadSynchronous())
	{
		OutGloves = NewObject<USkeletalMeshComponent>(Owner, *FString::Printf(TEXT("%sGloves"), Name));
		OutGloves->SetupAttachment(Arms);
		OutGloves->SetSkeletalMeshAsset(GlovesAsset);
		OutGloves->SetLeaderPoseComponent(Arms);
		OutGloves->SetVisibility(false);
		OutGloves->SetCastShadow(false);
		OutGloves->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		OutGloves->RegisterComponent();
	}
	return Arms;
}

void UKochTrueFirstPersonComponent::ShowArms(USkeletalMeshComponent* Arms, USkeletalMeshComponent* Gloves, bool bShow)
{
	static const FName ArmBones[] = { FName(TEXT("upperarm_l")), FName(TEXT("upperarm_r")) };
	Arms->SetVisibility(bShow);
	if (Gloves)
	{
		Gloves->SetVisibility(bShow);
	}
	// the body's arms (and every outfit sleeve on them) go while either first-person set shows; shadows lose the arms too
	const bool bAnyShown = (AuthoredArms && AuthoredArms->IsVisible()) || (ItemArms && ItemArms->IsVisible());
	auto HideArms = [bAnyShown](USkinnedMeshComponent* Mesh)
	{
		for (const FName Bone : ArmBones)
		{
			if (Mesh && Mesh->GetBoneIndex(Bone) != INDEX_NONE)
			{
				bAnyShown ? Mesh->HideBoneByName(Bone, PBO_None) : Mesh->UnHideBoneByName(Bone);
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
		Watch->SetVisibility(!bAnyShown && bWatchPlaced);
	}
}

bool UKochTrueFirstPersonComponent::IsAuthoredWeapon(const AShooterWeapon* Weapon) const
{
	const UKochWeaponData* Data = Weapon ? Weapon->GetWeaponData() : nullptr;
	return Data && FSoftObjectPath(Data) == AuthoredWeaponData.ToSoftObjectPath();
}

void UKochTrueFirstPersonComponent::UpdateItemGun()
{
	AShooterWeapon* Weapon = HeldWeapon.Get();
	USkeletalMeshComponent* Gun = HeldGun.Get();
	if (!(Weapon && Gun && Gun->GetAttachParent() == WeaponPivot && !IsAuthoredWeapon(Weapon)))
	{
		Gun = nullptr;
	}
	if (Gun == ItemGun.Get())
	{
		return;
	}
	ItemGun = Gun;
	if (!Gun)
	{
		return;
	}
	// the template guns (pistol, rifle, shotgun meshes): root on the pistol grip, bore along the muzzle socket's X;
	// support point: the rifle's GripPoint_002, else the shotgun's pump (between its magazine-tube and barrel sockets),
	// else none (pistol: the left fist wraps the right)
	static const FName MuzzleName(TEXT("Muzzle"));
	static const FName GripNames[] = { FName(TEXT("GripPoint")), FName(TEXT("Grip")) };
	static const FName SupportName(TEXT("GripPoint_002"));
	static const FName MagazineName(TEXT("Magazine"));
	static const FName BarrelName(TEXT("Barrel"));
	const FQuat Bore = Gun->DoesSocketExist(MuzzleName)
		? Gun->GetSocketTransform(MuzzleName, RTS_Component).GetRotation()
		: FRotationMatrix::MakeFromXZ(FVector(0.0, 1.0, 0.0), FVector::UpVector).ToQuat();
	FVector Grip = FVector::ZeroVector;
	for (const FName Name : GripNames)
	{
		if (Gun->DoesSocketExist(Name))
		{
			Grip = Gun->GetSocketTransform(Name, RTS_Component).GetLocation();
			break;
		}
	}
	ItemGunRight = FTransform(Bore, Grip);
	bItemGunLeftWraps = false;
	if (Gun->DoesSocketExist(SupportName))
	{
		ItemGunLeft = FTransform(Bore, Gun->GetSocketTransform(SupportName, RTS_Component).GetLocation());
	}
	else if (Gun->DoesSocketExist(MagazineName) && Gun->DoesSocketExist(BarrelName))
	{
		ItemGunLeft = FTransform(Bore, (Gun->GetSocketTransform(MagazineName, RTS_Component).GetLocation()
			+ Gun->GetSocketTransform(BarrelName, RTS_Component).GetLocation()) * 0.5);
	}
	else
	{
		// in the bore frame (X ahead, Y right, Z up): the left fist just ahead, left and under the right one, its fingers
		// over the right hand's, its knuckles up the grip
		bItemGunLeftWraps = true;
		const FTransform Wrap(FRotationMatrix::MakeFromXZ(FVector(0.0, 1.0, 0.0), FVector(0.27, 0.0, 0.96)).ToQuat(), FVector(1.5, -3.2, -1.0));
		ItemGunLeft = Wrap * ItemGunRight;
	}
}

void UKochTrueFirstPersonComponent::UpdateItemArms()
{
	if (!ItemArms)
	{
		return;
	}
	AKochHandItem* Item = Inventory ? Cast<AKochHandItem>(Inventory->GetHeldItem()) : nullptr;
	if (Item && !Item->IsEquipped())
	{
		Item = nullptr;
	}
	AKochHandItem* Previous = ArmsItem.Get();
	if (Item == Previous)
	{
		return;
	}
	// the arms read the item's pose: they tick after it
	if (Previous)
	{
		ItemArms->PrimaryComponentTick.RemovePrerequisite(Previous, Previous->PrimaryActorTick);
	}
	if (Item)
	{
		ItemArms->PrimaryComponentTick.AddPrerequisite(Item, Item->PrimaryActorTick);
	}
	ArmsItem = Item;
}

namespace
{
	/** A key of a first-person path: a frame (camera or case space, cm) at Time (seconds or progress). */
	struct FKochPathKey
	{
		float Time;
		FVector Location;
		FQuat Rotation;
	};

	FQuat KochTurnXZ(const FVector& X, const FVector& Z)
	{
		return FRotationMatrix::MakeFromXZ(X, Z).ToQuat();
	}

	FQuat KochTurnZX(const FVector& Z, const FVector& X)
	{
		return FRotationMatrix::MakeFromZX(Z, X).ToQuat();
	}

	/** Catmull-Rom through the keys' locations on uneven times (still at the first and last key), turns eased between keys. */
	FTransform KochPath(const FKochPathKey* Keys, int32 Num, float Time)
	{
		if (Time <= Keys[0].Time)
		{
			return FTransform(Keys[0].Rotation, Keys[0].Location);
		}
		for (int32 I = 0; I + 1 < Num; ++I)
		{
			const float T0 = Keys[I].Time;
			const float T1 = Keys[I + 1].Time;
			if (Time >= T1)
			{
				continue;
			}
			auto Tangent = [&](int32 K) -> FVector
			{
				if (K <= 0 || K >= Num - 1)
				{
					return FVector::ZeroVector;
				}
				const float Span = FMath::Max(Keys[K + 1].Time - Keys[K - 1].Time, UE_KINDA_SMALL_NUMBER);
				return (Keys[K + 1].Location - Keys[K - 1].Location) / Span * (T1 - T0);
			};
			const float Alpha = (Time - T0) / FMath::Max(T1 - T0, UE_KINDA_SMALL_NUMBER);
			return FTransform(FQuat::Slerp(Keys[I].Rotation, Keys[I + 1].Rotation, FMath::SmoothStep(0.0f, 1.0f, Alpha)).GetNormalized(),
				FMath::CubicInterp(Keys[I].Location, Tangent(I), Keys[I + 1].Location, Tangent(I + 1), Alpha));
		}
		return FTransform(Keys[Num - 1].Rotation, Keys[Num - 1].Location);
	}

	/** 0 before From, 1 after To, eased between. */
	float KochRamp(float Value, float From, float To)
	{
		return FMath::SmoothStep(From, To, Value);
	}

	// guitar case sequence (draw: progress 0 -> 1; packing runs it backwards). The case model: long axis Z (body at -Z,
	// neck at +Z), back with the straps +X, 105 x 36 x 11 cm (Scripts/Blender/build_guitar_case.py)
	constexpr float CaseSplit = 0.5f;   // progress where the rifle becomes the gameplay gun (draw: raised, holster: put away)

	/** The rifle's pivot (rear sight, X along the bore) in the case: stock up under the opened top, the pistol grip toward
	 *  the player (sights to the back, +X) so pulling it out is a pure pitch into the hold; it comes out of the top like a
	 *  sword from a sheath. */
	const FTransform CasePivotInCase(KochTurnXZ(FVector(0.0, 0.0, -1.0), FVector(1.0, 0.0, 0.0)), FVector(0.0, 0.0, 26.0));

	/** The left fist round the neck's rim (half width 7.1 cm there). */
	const FTransform CaseNeckGrip(KochTurnXZ(FVector(0.0, 1.0, 0.0), FVector(0.0, 0.0, 1.0)), FVector(0.0, -8.6, 30.0));
}

void UKochTrueFirstPersonComponent::UpdateThrowArms()
{
	if (!ThrowGrenade || !Inventory || !AuthoredArms || !ItemArms)
	{
		return;
	}
	static const FName LeftArm(TEXT("upperarm_l"));
	static const FName RightArm(TEXT("upperarm_r"));
	const float Time = Inventory->GetThrowTime();
	if (Time < 0.0f)
	{
		if (bThrowShown)
		{
			bThrowShown = false;
			ThrowBlend = 0.0f;
			ThrowGrenade->SetVisibility(false);
			if (bThrowFromGun)
			{
				AuthoredArms->UnHideBoneByName(LeftArm);
				ItemArms->UnHideBoneByName(RightArm);
			}
		}
		return;
	}
	if (!bThrowShown)
	{
		// with a gun up the gun arms keep the right hand and the item arms draw only the throwing left arm (glove meshes
		// follow their arms' hidden bones)
		bThrowShown = true;
		bThrowFromGun = bAuthoredOnGun;
		const UClass* Class = Inventory->GetThrowableClass(Inventory->IsThrowingFlashbang());
		const AKochThrowable* Default = Class ? Class->GetDefaultObject<AKochThrowable>() : nullptr;
		const UStaticMeshComponent* Model = Default ? Default->GetMesh() : nullptr;
		ThrowGrenade->SetStaticMesh(Model ? Model->GetStaticMesh() : nullptr);
		ThrowGrenade->SetRelativeScale3D(Model ? Model->GetRelativeScale3D() : FVector::OneVector);
		if (bThrowFromGun)
		{
			AuthoredArms->HideBoneByName(LeftArm, PBO_None);
			ItemArms->HideBoneByName(RightArm, PBO_None);
		}
	}

	// overhand off-hand throw: taken low (out of view), shown in the lower left for a moment (the pin), cocked beside the
	// head, swung forward to the release point; the palm turns toward the middle of the view so the grenade shows beside
	// the hand (palm forward hides it behind). Fist turns: X away from the palm, Z toward the index finger.
	const float Windup = Inventory->GetThrowWindup();
	const float Recover = Inventory->GetThrowRecover();
	const FKochPathKey Keys[] =
	{
		{ 0.18f * Windup,           FVector(16.0, -24.0, -38.0),        KochTurnXZ(FVector(0.3, 1.0, 0.3), FVector(0.0, 0.0, 1.0)) },
		{ 0.4f * Windup,            FVector(30.0, -17.0, -14.0),        KochTurnXZ(FVector(0.1, 0.3, 1.0), FVector(0.3, -1.0, 0.0)) },
		{ 0.52f * Windup,           FVector(31.0, -16.0, -12.0),        KochTurnXZ(FVector(0.1, 0.4, 1.0), FVector(0.3, -1.0, 0.1)) },
		{ 0.8f * Windup,            FVector(4.0, -27.0, 6.0),           KochTurnXZ(FVector(0.4, 0.9, 0.2), FVector(0.6, -0.2, 0.8)) },
		{ Windup,                   Inventory->GetThrowReleaseOffset(), KochTurnXZ(FVector(0.7, 0.5, -0.4), FVector(0.3, -0.3, 0.9)) },
		{ Windup + 0.5f * Recover,  FVector(34.0, 0.0, -26.0),          KochTurnXZ(FVector(0.3, 0.3, -0.9), FVector(0.8, -0.4, 0.2)) },
	};
	constexpr int32 NumKeys = UE_ARRAY_COUNT(Keys);
	FTransform GrenadeInView = KochPath(Keys, NumKeys, Time);
	GrenadeInView.SetScale3D(ThrowGrenade->GetRelativeScale3D());
	ThrowGrenade->SetRelativeTransform(GrenadeInView);
	// in the hand from when it comes up until it leaves (the inventory spawns the real one then)
	ThrowGrenade->SetVisibility(Time >= 0.15f * Windup && Time < Windup);
	// the hand blends onto the path from its rest and back again after the follow-through
	ThrowBlend = Time < Keys[0].Time ? KochRamp(Time, 0.0f, Keys[0].Time) : 1.0f - KochRamp(Time, Keys[NumKeys - 1].Time, Windup + Recover);
}

void UKochTrueFirstPersonComponent::UpdateCaseArms()
{
	if (!CaseView || !Inventory || !AuthoredArms)
	{
		return;
	}
	const UWorld* World = GetWorld();
	const EKochHandsState State = Inventory->GetHandsState();
	if (static_cast<uint8>(State) != LastCaseHandsState)
	{
		// a hands state change ends a running sequence (its own end, a death, a switch) and may start the next one
		LastCaseHandsState = static_cast<uint8>(State);
		CaseProgress = -1.0f;
		AShooterWeapon* Primary = Inventory->GetWeaponInSlot(EKochItemSlot::Primary);
		const UKochGuitarCaseComponent* Case = GetOwner()->FindComponentByClass<UKochGuitarCaseComponent>();
		if (Primary && Case && Inventory->GetHeldWeapon() == Primary)
		{
			if (State == EKochHandsState::Drawing && Inventory->IsPrimaryInCase())
			{
				bCaseDraw = true;
				CaseFirst = Case->GetOpenTime();
				CaseSecond = Case->GetPullTime();
				CaseProgress = 0.0f;
			}
			else if (State == EKochHandsState::Holstering && Inventory->IsPacking())
			{
				bCaseDraw = false;
				CaseFirst = Case->GetStowTime();
				CaseSecond = Case->GetCloseTime();
				CaseProgress = 1.0f;
			}
		}
		if (CaseProgress >= 0.0f)
		{
			CaseStartTime = World->GetTimeSeconds();
			if (CaseView->GetStaticMesh() != Case->GetStaticMesh())
			{
				CaseView->SetStaticMesh(Case->GetStaticMesh());
				for (int32 Slot = 0; Slot < Case->GetNumMaterials(); ++Slot)
				{
					CaseView->SetMaterial(Slot, Case->GetMaterial(Slot));
				}
			}
		}
	}
	if (CaseProgress < 0.0f)
	{
		if (CaseView->IsVisible())
		{
			CaseView->SetVisibility(false);
			AuthoredGun->SetVisibility(bAuthoredOnGun);
		}
		return;
	}

	// progress on the gameplay clock: the rifle is the gameplay gun exactly from CaseSplit on (draw: raised after the
	// unzip; holster: put away before the zip)
	const float Time = static_cast<float>(World->GetTimeSeconds() - CaseStartTime);
	const float First = FMath::Max(CaseFirst, 0.01f);
	const float Second = FMath::Max(CaseSecond, 0.01f);
	if (Time > First + Second + 0.1f)
	{
		CaseProgress = -1.0f;
		CaseView->SetVisibility(false);
		AuthoredGun->SetVisibility(bAuthoredOnGun);
		return;
	}
	CaseProgress = bCaseDraw
		? (Time < First ? CaseSplit * Time / First : CaseSplit + (1.0f - CaseSplit) * FMath::Min((Time - First) / Second, 1.0f))
		: (Time < First ? 1.0f - (1.0f - CaseSplit) * Time / First : CaseSplit * (1.0f - FMath::Min((Time - First) / Second, 1.0f)));
	const float P = CaseProgress;

	// the case swings round from the back (low right), is held upright in front, low and in the middle (only its top
	// quarter in view, front toward the player, within easy reach of both hands), its top leaning a little toward the
	// player so the rifle inside points down and slightly ahead: pulled out, it only pitches up into the hold (a sideways
	// lean swings the barrel round across the view); it drops away to the left once the rifle is out
	const FQuat Held = KochTurnZX(FVector(-0.12, -0.12, 0.98), FVector(0.99, 0.0, 0.12));
	const FQuat Away = KochTurnZX(FVector(0.3, -0.8, 0.5), FVector(0.8, 0.0, -0.6));
	const FKochPathKey CaseKeys[] =
	{
		{ 0.0f,  FVector(25.0, 35.0, -80.0),   KochTurnZX(FVector(0.1, 0.5, 0.86), FVector(0.9, 0.0, -0.4)) },
		{ 0.12f, FVector(44.5, 6.5, -58.5),    KochTurnZX(FVector(-0.18, -0.2, 0.96), FVector(0.98, 0.0, 0.18)) },   // overshoot
		{ 0.18f, FVector(44.0, 8.0, -61.0),    Held },
		{ 0.66f, FVector(45.0, 8.0, -62.0),    Held },
		{ 0.8f,  FVector(30.0, -25.0, -80.0),  Away },
		{ 0.95f, FVector(12.0, -35.0, -100.0), Away },
	};
	const FTransform CaseInView = KochPath(CaseKeys, UE_ARRAY_COUNT(CaseKeys), P);
	CaseView->SetRelativeTransform(CaseInView);
	CaseView->SetVisibility(P > 0.02f && P < 0.92f);

	// the rifle: in the case until it is pulled, then up out of the top (stock first), swung to the pack's hold (this
	// frame's authored pose, so the hand-over to the gun arms is seamless)
	const FTransform AuthoredPivot = AuthoredPivotInGun
		* (AuthoredGunOnHand * AuthoredArms->GetSocketTransform(TrueFpHandBone, RTS_Component) * AuthoredArms->GetRelativeTransform());
	// the rifle leaves the case where it was held: its first keys stay put while the case drops away
	constexpr float CaseLetGo = 0.66f;
	const FTransform HeldCase = P > CaseLetGo ? KochPath(CaseKeys, UE_ARRAY_COUNT(CaseKeys), CaseLetGo) : CaseInView;
	const FTransform InCase = CasePivotInCase * HeldCase;
	FTransform Pivot = InCase;
	if (P > CaseSplit)
	{
		const FQuat From = InCase.GetRotation();
		const FQuat To = AuthoredPivot.GetRotation();
		const FKochPathKey RifleKeys[] =
		{
			{ CaseSplit, InCase.GetLocation(), From },
			{ CaseLetGo, InCase.GetLocation() + HeldCase.TransformVectorNoScale(FVector(-5.0, 0.0, 22.0)), FQuat::Slerp(From, To, 0.1f) },
			{ 0.84f,     AuthoredPivot.GetLocation() + FVector(-4.0, -2.0, -8.0), FQuat::Slerp(From, To, 0.8f) },
			{ 0.93f,     AuthoredPivot.GetLocation() + FVector(0.0, 0.0, -1.2), To },   // settles into the hold
			{ 1.0f,      AuthoredPivot.GetLocation(), To },
		};
		Pivot = KochPath(RifleKeys, UE_ARRAY_COUNT(RifleKeys), P);
	}
	CaseGunInView = AuthoredPivotInGun.Inverse() * Pivot;
	// the gameplay gun stays on the pivot (deactivated) while the case is zipped over it: only the pulled-out part shows
	AuthoredGun->SetVisibility(bAuthoredOnGun && P >= CaseSplit);
	if (bAuthoredOnGun && ViewMotion)
	{
		ViewMotion->SetExternalHoldPose(&Pivot);
	}
}

void UKochTrueFirstPersonComponent::ApplyArms()
{
	UKochItemArmsAnimInstance* ItemAnim = ItemArms ? Cast<UKochItemArmsAnimInstance>(ItemArms->GetAnimInstance()) : nullptr;
	if (!ItemAnim || !AuthoredArms)
	{
		return;
	}
	const bool bCase = CaseProgress >= 0.0f;
	if (bCase)
	{
		// right: the zipper's puller down the top's +Y rim (1.5 cm outside it), then into the top for the rifle's grip;
		// left: the case's neck, then the handguard
		const float P = CaseProgress;
		const FQuat Pull = KochTurnXZ(FVector(0.0, -1.0, 0.0), FVector(0.0, 0.0, 1.0));
		const FKochPathKey ZipperKeys[] =
		{
			{ 0.16f, FVector(0.0, 10.6, 47.0), Pull },
			{ 0.24f, FVector(0.0, 10.9, 41.0), Pull },
			{ 0.32f, FVector(0.0, 9.7, 35.0),  Pull },
			{ 0.4f,  FVector(0.0, 8.6, 29.0),  Pull },
		};
		const FKochHandGoal Zipper(CaseView, KochPath(ZipperKeys, UE_ARRAY_COUNT(ZipperKeys), P), EKochHandHold::Fist);
		const FKochHandGoal Neck(CaseView, CaseNeckGrip, EKochHandHold::Fist);
		const FKochHandGoal Rifle(Camera, CaseGunInView, EKochHandHold::Rifle);
		const float Reach = KochRamp(P, 0.06f, 0.16f);
		ItemAnim->SetHand(0, &Zipper, &Rifle, KochRamp(P, 0.4f, CaseSplit), Reach);
		ItemAnim->SetHand(1, &Neck, &Rifle, KochRamp(P, 0.7f, 0.88f), Reach);
	}
	else
	{
		// the fist closes 2.5 cm behind the grenade's centre (toward the palm): it sits in the fingers, visible, not buried
		static const FTransform FistInGrenade(FVector(-2.5, 0.0, 0.0));
		const FKochHandGoal Grenade(ThrowGrenade, FistInGrenade, EKochHandHold::Fist);
		if (USkeletalMeshComponent* Gun = ItemGun.Get())
		{
			// a gun the pack does not animate: both hands on its own grip frames; a throw takes the left one off it
			const FKochHandGoal Right(Gun, ItemGunRight, EKochHandHold::RifleGrip);
			const FKochHandGoal Left(Gun, ItemGunLeft, bItemGunLeftWraps ? EKochHandHold::Fist : EKochHandHold::RifleGrip);
			ItemAnim->SetHand(0, &Right);
			ItemAnim->SetHand(1, &Left, bThrowShown ? &Grenade : nullptr, bThrowShown ? ThrowBlend : 0.0f);
		}
		else
		{
			if (const AKochHandItem* Item = ArmsItem.Get())
			{
				const FKochHandGoal Grip(Item->GetViewRoot(), Item->GetHandGrip(), EKochHandHold::Fist);
				ItemAnim->SetHand(0, &Grip);
			}
			else
			{
				ItemAnim->SetHand(0, nullptr, nullptr, 0.0f, 0.0f);
			}
			if (bThrowShown)
			{
				ItemAnim->SetHand(1, &Grenade, nullptr, 0.0f, ThrowBlend, bThrowFromGun);
			}
			else
			{
				ItemAnim->SetHand(1, nullptr, nullptr, 0.0f, 0.0f);
			}
		}
	}

	// which arms show: the gun arms hold the pack's AK unless the case sequence has it; the item arms do everything else
	const bool bItemArms = ArmsItem.IsValid() || ItemGun.IsValid() || bThrowShown || bCase;
	const bool bGunArms = bAuthoredOnGun && !bCase;
	if (ItemArms->IsVisible() != bItemArms)
	{
		ShowArms(ItemArms, ItemGloves, bItemArms);
	}
	if (AuthoredArms->IsVisible() != bGunArms)
	{
		ShowArms(AuthoredArms, AuthoredGloves, bGunArms);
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
	const bool bOnGun = Weapon && Gun && Gun->GetAttachParent() == WeaponPivot && AuthoredArms && AuthoredGun && IsAuthoredWeapon(Weapon);

	// the pack's AK is drawn instead of the gun's own static model while the gun is on the pivot
	if (bOnGun != bAuthoredOnGun)
	{
		bAuthoredOnGun = bOnGun;
		AuthoredGun->SetVisibility(bOnGun);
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
		else if (HandsState == EKochHandsState::Holstering && !Inventory->IsPacking())
		{
			// (into the guitar case the item arms' case sequence holds the rifle, see UpdateCaseArms)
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
