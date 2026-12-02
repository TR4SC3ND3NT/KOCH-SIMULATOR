// See KochInteriorLightingSubsystem.h.

#include "KochInteriorLightingSubsystem.h"
#include "KochSimulator.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/LightComponent.h"
#include "Components/RectLightComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/RectLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

bool UKochInteriorLightingSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochInteriorLightingSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (LightingMap.IsEmpty() || UGameplayStatics::GetCurrentLevelName(&InWorld, true) != LightingMap)
	{
		return;
	}

	// Less haze: the blue fog fills the hall.
	int32 Fogs = 0;
	if (!FMath::IsNearlyEqual(FogDensityScale, 1.0f))
	{
		for (TActorIterator<AExponentialHeightFog> It(&InWorld); It; ++It)
		{
			if (UExponentialHeightFogComponent* Fog = It->GetComponent())
			{
				Fog->SetFogDensity(Fog->FogDensity * FogDensityScale);
				++Fogs;
			}
		}
	}

	// Warm ceiling fixtures pointing down.
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (const FVector& Spot : LightSpots)
	{
		ARectLight* Fixture = InWorld.SpawnActor<ARectLight>(Spot, FRotator(-90.0, 0.0, 0.0), Params);
		if (!Fixture)
		{
			continue;
		}
		Fixture->SetMobility(EComponentMobility::Movable);
		URectLightComponent* Light = Fixture->RectLightComponent;
		Light->SetIntensityUnits(ELightUnits::Lumens);
		Light->SetIntensity(LightLumens);
		Light->SetLightColor(LightColor);
		Light->SetAttenuationRadius(LightRadius);
		Light->SetSourceWidth(60.0f);
		Light->SetSourceHeight(60.0f);
		Light->SetCastShadows(true);
		Fixtures.Add(Fixture);
	}
	UE_LOG(LogKochSimulator, Log, TEXT("Interior lighting: %d fixtures, %d fog actors softened"), Fixtures.Num(), Fogs);
	InWorld.GetTimerManager().SetTimer(VisibilityTimer, this, &UKochInteriorLightingSubsystem::UpdateVisibility, 0.5f, true, 0.0f);
}

void UKochInteriorLightingSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(VisibilityTimer);
	}
	Super::Deinitialize();
}

void UKochInteriorLightingSubsystem::UpdateVisibility()
{
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Player)
	{
		return;
	}
	// Each lamp is on only near the player (92+ lamps with shadows would not fit the frame budget).
	const FVector PlayerLocation = Player->GetActorLocation();
	const float OnDistSq = FMath::Square(OnDistance);
	for (ARectLight* Fixture : Fixtures)
	{
		if (!Fixture)
		{
			continue;
		}
		ULightComponent* Light = Fixture->GetLightComponent();
		const bool bOn = FVector::DistSquared(Fixture->GetActorLocation(), PlayerLocation) < OnDistSq;
		if (Light->IsVisible() != bOn)
		{
			Light->SetVisibility(bOn);
		}
	}
}
