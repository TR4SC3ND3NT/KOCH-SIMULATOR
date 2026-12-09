// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Camera/PlayerCameraManager.h"
#include "KochSimulatorCameraManager.generated.h"

/**
 *  Basic First Person camera manager.
 *  Limits min/max look pitch and applies the player's FOV setting (UKochGameUserSettings).
 */
UCLASS()
class AKochSimulatorCameraManager : public APlayerCameraManager
{
	GENERATED_BODY()

public:

	/** Constructor */
	AKochSimulatorCameraManager();

protected:

	/** Scales the camera's FOV from the authored hip FOV to the player's, so ADS zoom keeps its ratio. */
	virtual void UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime) override;
};
