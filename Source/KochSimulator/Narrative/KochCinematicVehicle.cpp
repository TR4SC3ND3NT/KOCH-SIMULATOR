// See KochCinematicVehicle.h.

#include "Narrative/KochCinematicVehicle.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

AKochCinematicVehicle::AKochCinematicVehicle()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork; // after Sequencer moved the actor this frame
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AKochCinematicVehicle::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	for (UStaticMeshComponent* Old : PartComponents)
	{
		if (Old)
		{
			Old->DestroyComponent();
		}
	}
	PartComponents.Reset();
	WheelIndices.Reset();
	WheelRest.Reset();
	for (int32 i = 0; i < Parts.Num(); ++i)
	{
		const FKochVehiclePart& Part = Parts[i];
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		Component->CreationMethod = EComponentCreationMethod::UserConstructionScript;
		Component->SetupAttachment(RootComponent);
		Component->SetStaticMesh(Part.Mesh);
		Component->SetRelativeTransform(Part.Transform);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCanEverAffectNavigation(false);
		Component->SetMobility(EComponentMobility::Movable);
		for (int32 Slot = 0; Slot < Part.Materials.Num(); ++Slot)
		{
			if (Part.Materials[Slot])
			{
				Component->SetMaterial(Slot, Part.Materials[Slot]);
			}
		}
		Component->RegisterComponent();
		PartComponents.Add(Component);
		if (Part.bWheel)
		{
			WheelIndices.Add(i);
			WheelRest.Add(Part.Transform);
		}
	}
}

void AKochCinematicVehicle::BeginPlay()
{
	Super::BeginPlay();
	LastLocation = GetActorLocation();
	SetActorTickEnabled(WheelIndices.Num() > 0);
}

void AKochCinematicVehicle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const FVector Location = GetActorLocation();
	// signed distance along the vehicle's front: reversing turns the wheels back
	const float Moved = static_cast<float>(FVector::DotProduct(Location - LastLocation, GetActorForwardVector()));
	LastLocation = Location;
	if (FMath::IsNearlyZero(Moved, 0.01f))
	{
		return;
	}
	RollDegrees = FMath::Fmod(RollDegrees - FMath::RadiansToDegrees(Moved / WheelRadius), 360.0f);
	for (int32 i = 0; i < WheelIndices.Num(); ++i)
	{
		if (UStaticMeshComponent* Wheel = PartComponents.IsValidIndex(WheelIndices[i]) ? PartComponents[WheelIndices[i]].Get() : nullptr)
		{
			FTransform Spun = WheelRest[i];
			Spun.SetRotation(WheelRest[i].GetRotation() * FQuat(FVector::YAxisVector, FMath::DegreesToRadians(RollDegrees)));
			Wheel->SetRelativeTransform(Spun);
		}
	}
}
