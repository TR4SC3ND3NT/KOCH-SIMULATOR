// See KochImpactEffects.h.

#include "Combat/KochImpactEffects.h"
#include "Components/DecalComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
	/** Random entry, or null for an empty list. */
	UMaterialInterface* PickImpactDecal(const TArray<TObjectPtr<UMaterialInterface>>& Decals)
	{
		return Decals.Num() > 0 ? Decals[FMath::RandHelper(Decals.Num())].Get() : nullptr;
	}
}

const FKochImpactEffect& UKochImpactEffectSet::FindEffect(EKochSurface Surface) const
{
	const FKochImpactEffect* Found = Surfaces.Find(Surface);
	return Found ? *Found : Default;
}

bool UKochImpactSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochImpactSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SpreadTimer);
	}
	Super::Deinitialize();
}

bool UKochImpactSubsystem::SpawnFX(UNiagaraSystem* System, const FVector& Location, const FRotator& Rotation, bool bForce)
{
	if (!System)
	{
		return false;
	}

	UWorld* World = GetWorld();
	const double Now = World->GetTimeSeconds();
	if (FXStartTimes.Num() < MaxFX)
	{
		FXStartTimes.Add(Now);
	}
	else if (bForce || Now - FXStartTimes[NextFX] >= FXSlotTime)
	{
		FXStartTimes[NextFX] = Now;
		NextFX = (NextFX + 1) % MaxFX;
	}
	else
	{
		return false;
	}

	// pooled: a rifle fires 10 of these a second
	UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, Location, Rotation, FVector::OneVector, true, true, ENCPoolMethod::AutoRelease);
	return true;
}

void UKochImpactSubsystem::PlayImpact(const UKochImpactEffectSet& Effects, const FHitResult& Hit, const FVector& ShotDirection, EKochSurface Surface, float GoreScale)
{
	UWorld* World = GetWorld();
	const FKochImpactEffect& Effect = Effects.FindEffect(Surface);
	const FVector Location = Hit.ImpactPoint;
	const bool bFlesh = Surface == EKochSurface::Flesh;

	SpawnFX(Effect.Particles, Location, Hit.ImpactNormal.Rotation());

	if (Effect.Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, Effect.Sound, Location, FRotator::ZeroRotator);
	}

	if (UMaterialInterface* Decal = PickImpactDecal(Effect.Decals))
	{
		const float Scale = bFlesh ? FMath::Sqrt(GoreScale) : 1.0f;
		SpawnDecal(Decal, FMath::FRandRange(Effect.DecalRadius.X, Effect.DecalRadius.Y) * Scale, Hit.GetComponent(), Hit.BoneName, Location, Hit.ImpactNormal, Decals, NextDecal, MaxDecals);
	}

	UMaterialInterface* Splatter = bFlesh ? PickImpactDecal(Effects.BloodSplatterDecals) : nullptr;
	if (Splatter && !ShotDirection.IsNearlyZero())
	{
		// spray leaves along the shot, sagging a little; it lands on the first non-pawn surface behind the victim
		FHitResult Behind;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(KochBloodSplatter), true, Hit.GetActor());
		// a rifle at close range paints the wall far and wide; a pistol from across the yard barely reaches it
		const FVector SprayDirection = (ShotDirection + FVector(0.0, 0.0, -0.15)).GetSafeNormal();
		const float Reach = Effects.BloodSplatterDistance * GoreScale;
		if (World->LineTraceSingleByChannel(Behind, Location, Location + SprayDirection * Reach, Koch::BulletChannel, Params)
			&& !Cast<APawn>(Behind.GetActor()))
		{
			// farther surfaces get a wider, thinner spray
			const float Spread = FMath::Lerp(0.8f, 1.25f, Behind.Time);
			SpawnDecal(Splatter, FMath::FRandRange(Effects.BloodSplatterRadius.X, Effects.BloodSplatterRadius.Y) * GoreScale * Spread, Behind.GetComponent(), Behind.BoneName,
				Behind.ImpactPoint, Behind.ImpactNormal, Decals, NextDecal, MaxDecals);
		}
	}
}

void UKochImpactSubsystem::SpawnWound(const UKochImpactEffectSet& Effects, UPrimitiveComponent* Body, FName Bone, const FVector& Location, const FVector& Normal, float RadiusScale)
{
	const FKochImpactEffect& Flesh = Effects.FindEffect(EKochSurface::Flesh);
	if (UMaterialInterface* Decal = PickImpactDecal(Flesh.Decals))
	{
		SpawnDecal(Decal, FMath::FRandRange(Flesh.DecalRadius.X, Flesh.DecalRadius.Y) * RadiusScale, Body, Bone, Location, Normal, Decals, NextDecal, MaxDecals);
	}
}

void UKochImpactSubsystem::SpawnBloodDrip(const UKochImpactEffectSet& Effects, const FVector& Location, const AActor* IgnoredActor, float Radius)
{
	UMaterialInterface* Drip = PickImpactDecal(Effects.BloodPoolDecals);
	if (!Drip)
	{
		return;
	}

	FHitResult Ground;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(KochBloodDrip), true, IgnoredActor);
	if (GetWorld()->LineTraceSingleByChannel(Ground, Location + FVector(0.0, 0.0, 20.0), Location - FVector(0.0, 0.0, 120.0), Koch::BulletChannel, Params)
		&& !Cast<APawn>(Ground.GetActor()))
	{
		SpawnDecal(Drip, Radius, nullptr, NAME_None, Ground.ImpactPoint, Ground.ImpactNormal, Decals, NextDecal, MaxDecals);
	}
}

void UKochImpactSubsystem::GetStats(int32& OutDecals, int32& OutPools, int32& OutRecentFX) const
{
	OutDecals = 0;
	for (const TWeakObjectPtr<UDecalComponent>& Decal : Decals)
	{
		OutDecals += Decal.IsValid() ? 1 : 0;
	}
	OutPools = 0;
	for (const TWeakObjectPtr<UDecalComponent>& Pool : Pools)
	{
		OutPools += Pool.IsValid() ? 1 : 0;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	OutRecentFX = 0;
	for (const double Start : FXStartTimes)
	{
		OutRecentFX += Now - Start < FXSlotTime ? 1 : 0;
	}
}

void UKochImpactSubsystem::SpawnBloodPool(const UKochImpactEffectSet& Effects, const FVector& Location, const AActor* IgnoredActor)
{
	UMaterialInterface* PoolDecal = PickImpactDecal(Effects.BloodPoolDecals);
	if (!PoolDecal)
	{
		return;
	}

	UWorld* World = GetWorld();
	FHitResult Ground;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(KochBloodPool), true, IgnoredActor);
	if (!World->LineTraceSingleByChannel(Ground, Location + FVector(0.0, 0.0, 30.0), Location - FVector(0.0, 0.0, 150.0), Koch::BulletChannel, Params)
		|| Cast<APawn>(Ground.GetActor()))
	{
		return;
	}

	// never attached: the pool stays on the floor even if the body is pushed away later
	UDecalComponent* Pool = SpawnDecal(PoolDecal, FMath::FRandRange(Effects.BloodPoolRadius.X, Effects.BloodPoolRadius.Y), nullptr, NAME_None,
		Ground.ImpactPoint, Ground.ImpactNormal, Pools, NextPool, MaxPools);
	if (!Pool)
	{
		return;
	}

	Pool->SetFadeIn(0.0f, Effects.BloodPoolFadeIn);

	FSpreadingPool& Entry = Spreading.AddDefaulted_GetRef();
	Entry.Decal = Pool;
	Entry.StartTime = World->GetTimeSeconds();
	Entry.Duration = Effects.BloodPoolSpreadTime;
	Entry.StartScale = Effects.BloodPoolStartScale;
	Pool->SetRelativeScale3D(FVector(1.0, Entry.StartScale, Entry.StartScale));

	if (!SpreadTimer.IsValid())
	{
		World->GetTimerManager().SetTimer(SpreadTimer, this, &UKochImpactSubsystem::UpdatePools, SpreadInterval, true);
	}
}

void UKochImpactSubsystem::UpdatePools()
{
	const double Now = GetWorld()->GetTimeSeconds();
	for (int32 Index = Spreading.Num() - 1; Index >= 0; --Index)
	{
		const FSpreadingPool& Entry = Spreading[Index];
		UDecalComponent* Pool = Entry.Decal.Get();
		const float Alpha = FMath::Clamp(static_cast<float>((Now - Entry.StartTime) / Entry.Duration), 0.0f, 1.0f);
		if (Pool)
		{
			// ease-out: blood spreads fast while the wound pumps, then creeps
			const float Scale = FMath::Lerp(Entry.StartScale, 1.0f, 1.0f - FMath::Square(1.0f - Alpha));
			Pool->SetRelativeScale3D(FVector(1.0, Scale, Scale));
		}
		if (!Pool || Alpha >= 1.0f)
		{
			Spreading.RemoveAtSwap(Index, EAllowShrinking::No);
		}
	}

	if (Spreading.IsEmpty())
	{
		GetWorld()->GetTimerManager().ClearTimer(SpreadTimer);
	}
}

UDecalComponent* UKochImpactSubsystem::SpawnDecal(UMaterialInterface* Material, float Radius, UPrimitiveComponent* OnComponent, FName BoneName, const FVector& Location, const FVector& Normal,
	TArray<TWeakObjectPtr<UDecalComponent>>& Ring, int32& NextIndex, int32 MaxCount)
{
	// a decal projects along its local +X; random roll hides the repeat
	FRotator Rotation = (-Normal).Rotation();
	Rotation.Roll = FMath::FRandRange(-180.0f, 180.0f);
	const FVector Size(DecalDepth, Radius, Radius);

	UDecalComponent* Decal = (OnComponent && OnComponent->Mobility == EComponentMobility::Movable)
		? UGameplayStatics::SpawnDecalAttached(Material, Size, OnComponent, BoneName, Location, Rotation, EAttachLocation::KeepWorldPosition)
		: UGameplayStatics::SpawnDecalAtLocation(GetWorld(), Material, Size, Location, Rotation);
	if (!Decal)
	{
		return nullptr;
	}

	// stop drawing once it covers under ~0.1 % of the screen
	Decal->SetFadeScreenSize(0.001f);

	if (Ring.Num() < MaxCount)
	{
		Ring.Add(Decal);
	}
	else
	{
		if (UDecalComponent* Oldest = Ring[NextIndex].Get())
		{
			Oldest->DestroyComponent();
		}
		Ring[NextIndex] = Decal;
		NextIndex = (NextIndex + 1) % MaxCount;
	}

	return Decal;
}
