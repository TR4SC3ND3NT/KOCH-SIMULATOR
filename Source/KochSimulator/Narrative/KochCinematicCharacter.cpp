// See KochCinematicCharacter.h. Followers use the leader pose like UKochTrueFirstPersonComponent::AddBodyParts.

#include "Narrative/KochCinematicCharacter.h"
#include "Player/KochHeroAppearance.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

namespace
{
	constexpr int32 KochCineOutfitSlots = 4; // DA_Hero has jacket, trousers, shoes; one spare
}

AKochCinematicCharacter::AKochCinematicCharacter()
{
	PrimaryActorTick.bCanEverTick = false;

	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetGenerateOverlapEvents(false);
	Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones; // off-screen cuts keep the pose
	Body->bCastDynamicShadow = true;
	RootComponent = Body;

	auto MakeFollower = [this](const TCHAR* Name) -> USkeletalMeshComponent*
	{
		USkeletalMeshComponent* Part = CreateDefaultSubobject<USkeletalMeshComponent>(Name);
		Part->SetupAttachment(Body);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		return Part;
	};
	Face = MakeFollower(TEXT("Face"));
	for (int32 i = 0; i < KochCineOutfitSlots; ++i)
	{
		OutfitParts.Add(MakeFollower(*FString::Printf(TEXT("Outfit%d"), i)));
	}

	Watch = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Watch"));
	Watch->SetupAttachment(Body, TEXT("hand_l"));
	Watch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Watch->SetCastShadow(false);

	Prop = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Prop"));
	Prop->SetupAttachment(Body, PropSocket);
	Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Prop->SetGenerateOverlapEvents(false);

	Appearance = TSoftObjectPtr<UKochHeroAppearance>(FSoftObjectPath(TEXT("/Game/KochSimulator/Characters/Hero/DA_Hero.DA_Hero")));
}

void AKochCinematicCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyAppearance(); // also in the editor, so cutscenes are framed on the real character
}

void AKochCinematicCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (IdleAnimation && !Body->GetSingleNodeInstance())
	{
		Body->PlayAnimation(IdleAnimation, true);
	}
}

void AKochCinematicCharacter::ApplyAppearance()
{
	const UKochHeroAppearance* Look = Appearance.LoadSynchronous();
	if (!Look)
	{
		return;
	}
	Body->SetSkeletalMeshAsset(Look->BodyMesh.LoadSynchronous());

	auto Follow = [this](USkeletalMeshComponent* Part, USkeletalMesh* Mesh)
	{
		Part->SetSkeletalMeshAsset(Mesh);
		Part->SetLeaderPoseComponent(Mesh ? Body.Get() : nullptr);
		Part->SetVisibility(Mesh != nullptr);
	};
	Follow(Face, Look->FaceMesh.LoadSynchronous());
	auto Paint = [](USkeletalMeshComponent* Part, const TArray<TSoftObjectPtr<UMaterialInterface>>& Materials)
	{
		for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
		{
			if (UMaterialInterface* Material = Materials[Slot].LoadSynchronous())
			{
				Part->SetMaterial(Slot, Material);
			}
		}
	};
	Paint(Body, Look->BodyMaterials);
	Paint(Face, Look->FaceMaterials);
	for (int32 i = 0; i < OutfitParts.Num(); ++i)
	{
		USkeletalMeshComponent* Part = OutfitParts[i];
		const FKochHeroPart* Piece = Look->Outfit.IsValidIndex(i) ? &Look->Outfit[i] : nullptr;
		Follow(Part, Piece ? Piece->Mesh.LoadSynchronous() : nullptr);
		if (!Piece)
		{
			continue;
		}
		for (int32 Slot = 0; Slot < Piece->Materials.Num(); ++Slot)
		{
			if (UMaterialInterface* Material = Piece->Materials[Slot].LoadSynchronous())
			{
				Part->SetMaterial(Slot, Material);
			}
		}
	}

	// the measured wrist frame of DA_Hero is relative to hand_l (see UKochTrueFirstPersonComponent::PlaceWatch);
	// in a cutscene the same transform on the socket is close enough at camera distance
	Watch->SetStaticMesh(Look->WatchMesh.LoadSynchronous());
	Watch->AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Look->WatchSocket);
	Watch->SetRelativeTransform(Look->WatchTransform);

	// placed in mesh space at the reference pose, then bound to the bone keeping that placement (as the gameplay guitar
	// case does), so it follows the spine without depending on the bone's axis convention
	Prop->SetStaticMesh(PropMesh);
	Prop->AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	Prop->SetRelativeTransform(PropTransform);
	if (Body->DoesSocketExist(PropSocket))
	{
		Prop->AttachToComponent(Body, FAttachmentTransformRules::KeepWorldTransform, PropSocket);
	}
	Prop->SetVisibility(PropMesh != nullptr);
}
