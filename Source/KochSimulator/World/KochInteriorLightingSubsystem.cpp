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
	// On only near the player and on his own storey; the nearest few cast shadows (every lamp with shadows, over four
	// floors, would not fit the frame budget).
	const FVector PlayerLocation = Player->GetActorLocation();
	const double OnDistSq = FMath::Square(static_cast<double>(OnDistance));
	TArray<TPair<double, ULightComponent*>, TInlineAllocator<32>> Lit;
	for (ARectLight* Fixture : Fixtures)
	{
		if (!Fixture)
		{
			continue;
		}
		ULightComponent* Light = Fixture->GetLightComponent();
		const FVector Offset = Fixture->GetActorLocation() - PlayerLocation;
		const double DistSq = Offset.SizeSquared();
		// on the stairs both storeys count
		const bool bOn = DistSq < OnDistSq && Offset.Z > -160.0 && Offset.Z < 420.0;
		if (Light->IsVisible() != bOn)
		{
			Light->SetVisibility(bOn);
		}
		if (bOn)
		{
			Lit.Emplace(DistSq, Light);
		}
	}
	Lit.Sort([](const TPair<double, ULightComponent*>& A, const TPair<double, ULightComponent*>& B) { return A.Key < B.Key; });
	for (int32 Index = 0; Index < Lit.Num(); ++Index)
	{
		const bool bShadow = Index < MaxShadowed;
		if (Lit[Index].Value->CastShadows != bShadow)
		{
			Lit[Index].Value->SetCastShadows(bShadow);
		}
	}
}
