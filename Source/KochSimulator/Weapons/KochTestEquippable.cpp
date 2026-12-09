// See KochTestEquippable.h.

#include "Weapons/KochTestEquippable.h"
#include "KochSimulator.h"
#include "KochSimulatorCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

AKochTestEquippable::AKochTestEquippable()
{
	PrimaryActorTick.bCanEverTick = false;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetCollisionProfileName(FName("NoCollision"));
	Mesh->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
	Mesh->SetOnlyOwnerSee(true);
	Mesh->SetCastShadow(false);

	// 6 x 4 x 10 cm box (the engine cube is 100 cm)
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (Cube.Succeeded())
	{
		Mesh->SetStaticMesh(Cube.Object);
	}
	Mesh->SetRelativeScale3D(FVector(0.06f, 0.04f, 0.10f));
}

void AKochTestEquippable::OnEquipped(ACharacter* Holder)
{
	const AKochSimulatorCharacter* KochHolder = Cast<AKochSimulatorCharacter>(Holder);
	if (USkeletalMeshComponent* Hands = KochHolder ? KochHolder->GetFirstPersonMesh() : nullptr)
	{
		AttachToComponent(Hands, FAttachmentTransformRules::SnapToTargetNotIncludingScale, HandSocket);
	}
	SetActorHiddenInGame(false);
	UE_LOG(LogKochSimulator, Log, TEXT("%s equipped by %s"), *GetName(), *GetNameSafe(Holder));
}

void AKochTestEquippable::OnUnequipped()
{
	StopPrimaryUse();
	SetActorHiddenInGame(true);
}

void AKochTestEquippable::StartPrimaryUse()
{
	bInUse = true;
	UE_LOG(LogKochSimulator, Log, TEXT("%s: use"), *GetName());
	if (UseSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, UseSound, GetActorLocation());
	}
}

void AKochTestEquippable::StopPrimaryUse()
{
	bInUse = false;
}
