// See KochTrueFirstPersonComponent.h.

#include "Player/KochTrueFirstPersonComponent.h"
#include "Player/KochHeroAppearance.h"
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
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"

namespace
{
	TAutoConsoleVariable<int32> CVarKochTrueFirstPerson(
		TEXT("koch.TrueFirstPerson"), 1,
		TEXT("1: the player sees his own MetaHuman body and holds the weapon in its hands (read when the pawn spawns). 0: template arms."),
		ECVF_Default);

	constexpr double TrueFpTeleportDistance = 60.0; // cm the eye may jump in a frame before the filters reset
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
	// after animation (bones final) and before the camera manager reads the camera
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	Appearance = TSoftObjectPtr<UKochHeroAppearance>(FSoftObjectPath(TEXT("/Game/KochSimulator/Characters/Hero/DA_Hero.DA_Hero")));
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

	AddTickPrerequisiteComponent(Body);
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
		UStaticMeshComponent* Watch = NewObject<UStaticMeshComponent>(Owner, TEXT("HeroWatch"));
		Watch->SetupAttachment(Body, LoadedAppearance->WatchSocket);
		Watch->SetRelativeTransform(LoadedAppearance->WatchTransform);
		Watch->SetStaticMesh(WatchAsset);
		Watch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Watch->SetCastShadow(false);
		Watch->RegisterComponent();
	}
}

void UKochTrueFirstPersonComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bActive || !Body || !ArmRig)
	{
		return;
	}
	AdoptRigAttachments();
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
	// eye = head bone + offset in view space without roll; tracked relative to the capsule so walking speed is not "bob"
	const FRotator Control = Owner->GetControlRotation();
	const FVector Eye = Body->GetSocketLocation(LoadedAppearance->HeadBone) + FRotator(Control.Pitch, Control.Yaw, 0.0).RotateVector(LoadedAppearance->EyeOffset);
	const FVector Root = Owner->GetActorLocation();
	const FVector Relative = Eye - Root;

	if (!bHasEye || FVector::DistSquared(Relative, SlowEye) > FMath::Square(TrueFpTeleportDistance))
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
