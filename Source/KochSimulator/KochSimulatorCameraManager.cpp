// Copyright Epic Games, Inc. All Rights Reserved.


#include "KochSimulatorCameraManager.h"
#include "UI/KochGameUserSettings.h"

AKochSimulatorCameraManager::AKochSimulatorCameraManager()
{
	// set the min/max pitch
	ViewPitchMin = -70.0f;
	ViewPitchMax = 80.0f;
}

void AKochSimulatorCameraManager::UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime)
{
	Super::UpdateViewTarget(OutVT, DeltaTime);

	// scale in tangent space: FOV' = 2 atan(tan(FOV/2) * tan(User/2) / tan(Design/2)); identity at the default 90
	const float UserFOV = UKochGameUserSettings::Get()->GetFieldOfView();
	if (!FMath::IsNearlyEqual(UserFOV, UKochGameUserSettings::DesignFieldOfView) && OutVT.POV.FOV > 1.0f)
	{
		const float Ratio = FMath::Tan(FMath::DegreesToRadians(UserFOV * 0.5f)) / FMath::Tan(FMath::DegreesToRadians(UKochGameUserSettings::DesignFieldOfView * 0.5f));
		OutVT.POV.FOV = FMath::RadiansToDegrees(2.0f * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(OutVT.POV.FOV * 0.5f)) * Ratio));
	}
}
