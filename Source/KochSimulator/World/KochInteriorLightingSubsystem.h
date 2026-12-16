// Lighting pass for the Block C hall at run time: warm ceiling lights along the hall and less blue haze. The lights only
// switch on while the player is in or near the hall (no cost elsewhere).
// Opt-in per machine: it does nothing until a Game ini sets LightingMap and the light spots
// ([/Script/KochSimulator.KochInteriorLightingSubsystem]). Nothing is written into the map, so R1's locked level
// files stay untouched; R1 can replace it with real light actors later.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochInteriorLightingSubsystem.generated.h"

class ARectLight;

UCLASS(config = Game)
class KOCHSIMULATOR_API UKochInteriorLightingSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	/** Switches each lamp on or off by the player's distance to it (2 Hz). */
	void UpdateVisibility();

	/** Short map name the pass applies to; empty = off. */
	UPROPERTY(config)
	FString LightingMap;

	/** World positions of the ceiling lights (cm). */
	UPROPERTY(config)
	TArray<FVector> LightSpots;

	/** Light output of one fixture (lumens) and reach (cm). */
	UPROPERTY(config)
	float LightLumens = 2600.0f;

	UPROPERTY(config)
	float LightRadius = 900.0f;

	UPROPERTY(config)
	FLinearColor LightColor = FLinearColor(1.0f, 0.93f, 0.82f);

	/** A lamp is on while the player is within this distance of it (cm). */
	UPROPERTY(config)
	float OnDistance = 2500.0f;

	/** This many of the nearest lamps cast shadows. */
	UPROPERTY(config)
	int32 MaxShadowed = 3;

	/** Multiplies the density of every height fog in the map (the blue haze); 1 = untouched. */
	UPROPERTY(config)
	float FogDensityScale = 0.35f;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ARectLight>> Fixtures;

	FTimerHandle VisibilityTimer;
};
