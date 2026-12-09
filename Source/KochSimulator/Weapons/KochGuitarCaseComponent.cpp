// See KochGuitarCaseComponent.h.

#include "Weapons/KochGuitarCaseComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

UKochGuitarCaseComponent::UKochGuitarCaseComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	SetCollisionProfileName(FName("NoCollision"));
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);

	// the world-space body: hidden from the owner's camera but casting the owner's shadow (needed for VSM)
	SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::WorldSpaceRepresentation);
	CastShadow = true;

	// on the back, neck up behind the left shoulder: 22 cm behind the spine, centre at chest height, tilted ~12 degrees
	BackTransform = FTransform(FRotator(0.0, 0.0, -12.0), FVector(-22.0, 0.0, 34.0));
}

void UKochGuitarCaseComponent::BeginPlay()
{
	Super::BeginPlay();

	// placed in actor space, then attached to the spine keeping that placement, so it follows the body's animation
	// without depending on the bone's axis convention
	const AActor* Owner = GetOwner();
	USkeletalMeshComponent* Body = Cast<USkeletalMeshComponent>(GetAttachParent());
	if (!Owner || !Body)
	{
		return;
	}
	SetWorldTransform(BackTransform * Owner->GetActorTransform());
	const FName Bone = Body->DoesSocketExist(AttachBone) ? AttachBone : NAME_None;
	AttachToComponent(Body, FAttachmentTransformRules::KeepWorldTransform, Bone);
}

void UKochGuitarCaseComponent::PlayOpen()
{
	PlayAtCase(OpenSound);
}

void UKochGuitarCaseComponent::PlayClose()
{
	PlayAtCase(CloseSound);
}

void UKochGuitarCaseComponent::PlayAtCase(USoundBase* Sound) const
{
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, GetComponentLocation(), FRotator::ZeroRotator, 1.0f, 1.0f, 0.0f,
			nullptr, nullptr, GetOwner());
	}
}
