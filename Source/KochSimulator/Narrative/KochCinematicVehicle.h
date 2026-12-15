// A vehicle for cutscenes (the bus the hero arrives on): body parts plus four wheels that turn by how far the actor
// moved since the last frame, so Sequencer only keys the actor's path. Ticks only while it moves. Meshes, wheel spots
// and radius come from Scripts/Unreal/story/import_bus.py (BP_Koch_CityBus). Owner: R2 / R4 cinematics.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KochCinematicVehicle.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;

USTRUCT(BlueprintType)
struct FKochVehiclePart
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	TObjectPtr<UStaticMesh> Mesh;

	/** Relative to the actor (cm, degrees); the actor's +X is the vehicle's front. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	FTransform Transform;

	/** Per-slot overrides; empty keeps the mesh's own. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	TArray<TObjectPtr<UMaterialInterface>> Materials;

	/** Turns about its local Y as the vehicle rolls (a wheel). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	bool bWheel = false;
};

UCLASS(Blueprintable)
class KOCHSIMULATOR_API AKochCinematicVehicle : public AActor
{
	GENERATED_BODY()

public:
	AKochCinematicVehicle();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle")
	TArray<FKochVehiclePart> Parts;

	/** cm */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vehicle", meta = (ClampMin = 1, Units = "cm"))
	float WheelRadius = 50.0f;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PartComponents;

	TArray<int32> WheelIndices;
	TArray<FTransform> WheelRest;
	FVector LastLocation = FVector::ZeroVector;
	float RollDegrees = 0.0f;
};
