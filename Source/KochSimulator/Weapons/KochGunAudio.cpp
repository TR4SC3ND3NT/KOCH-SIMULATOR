// See KochGunAudio.h.

#include "Weapons/KochGunAudio.h"
#include "Weapons/KochWeaponData.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

namespace KochGunAudio
{
	/** Below this volume a tail layer is not started at all. */
	constexpr float MinTailVolume = 0.05f;
}

bool UKochGunAudioSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochGunAudioSubsystem::PlayShot(const FKochGunSounds& Sounds, const FVector& Muzzle, AActor* Owner)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (Sounds.Close)
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sounds.Close, Muzzle, FRotator::ZeroRotator, 1.0f, 1.0f, 0.0f, nullptr, nullptr, Owner);
	}
	if (Sounds.Punch)
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sounds.Punch, Muzzle, FRotator::ZeroRotator, 1.0f, 1.0f, 0.0f, nullptr, nullptr, Owner);
	}
	if (Sounds.Mechanical)
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sounds.Mechanical, Muzzle, FRotator::ZeroRotator, 1.0f, 1.0f, 0.0f, nullptr, nullptr, Owner);
	}

	if (!Sounds.TailOutdoor && !Sounds.TailIndoor)
	{
		return;
	}

	// the tail is the space answering the shot, so it is judged where the shooter stands
	const FVector Origin = Owner ? Owner->GetActorLocation() : Muzzle;
	const float Enclosure = GetEnclosure(Origin);

	// equal-power crossfade: a half-open alley gets both tails without a loudness dip
	const float Indoor = FMath::Sin(Enclosure * UE_HALF_PI);
	const float Outdoor = FMath::Cos(Enclosure * UE_HALF_PI);
	USoundBase* IndoorTail = Sounds.TailIndoor ? Sounds.TailIndoor.Get() : Sounds.TailOutdoor.Get();
	USoundBase* OutdoorTail = Sounds.TailOutdoor ? Sounds.TailOutdoor.Get() : Sounds.TailIndoor.Get();
	if (Indoor >= KochGunAudio::MinTailVolume)
	{
		UGameplayStatics::PlaySoundAtLocation(World, IndoorTail, Muzzle, FRotator::ZeroRotator, Indoor, 1.0f, 0.0f, nullptr, nullptr, Owner);
	}
	if (Outdoor >= KochGunAudio::MinTailVolume)
	{
		UGameplayStatics::PlaySoundAtLocation(World, OutdoorTail, Muzzle, FRotator::ZeroRotator, Outdoor, 1.0f, 0.0f, nullptr, nullptr, Owner);
	}
}

float UKochGunAudioSubsystem::GetEnclosure(const FVector& Location)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (LastProbeTime >= 0.0 && Now - LastProbeTime < ProbeInterval
		&& FVector::DistSquared(Location, LastProbeLocation) < FMath::Square(ProbeReuseDistance))
	{
		return LastEnclosure;
	}

	LastEnclosure = ProbeEnclosure(Location);
	LastProbeLocation = Location;
	LastProbeTime = Now;
	return LastEnclosure;
}

float UKochGunAudioSubsystem::ProbeEnclosure(const FVector& Location) const
{
	// static geometry only: people, props and spent cases do not make a room
	const FCollisionObjectQueryParams Objects(ECC_WorldStatic);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(KochGunAudioProbe), false);
	const UWorld* World = GetWorld();

	auto Hits = [&](const FVector& Direction) -> bool
	{
		FHitResult Hit;
		return World->LineTraceSingleByObjectType(Hit, Location, Location + Direction * ProbeRange, Objects, Params);
	};

	// ceiling straight up, then four 45-degree upper diagonals (low ceilings and overhangs), then four walls
	const float Ceiling = Hits(FVector::UpVector) ? 1.0f : 0.0f;
	int32 Diagonals = 0;
	int32 Walls = 0;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const float Yaw = FMath::DegreesToRadians(45.0f + 90.0f * Index);
		const FVector Flat(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0f);
		Diagonals += Hits((Flat + FVector::UpVector).GetSafeNormal()) ? 1 : 0;
		Walls += Hits(Flat) ? 1 : 0;
	}

	// a roof decides it; walls alone (a street canyon or alley) only lean toward the room sound
	const float Roof = 0.65f * Ceiling + 0.35f * (Diagonals / 4.0f);
	return FMath::Clamp(0.7f * Roof + 0.3f * (Walls / 4.0f), 0.0f, 1.0f);
}
