// Layered gunshot playback: close blast + mechanical action at the gun, then a tail picked by the space around the
// shooter (open street vs corridor/room). Used by AShooterWeapon for weapons with a UKochWeaponData.
// Method: a handful of short static-geometry traces (ceiling, upper diagonals, walls) give an "enclosure" value 0..1
// that crossfades an outdoor and an indoor tail. This is the usual cheap stand-in for runtime reverb (tail selection by
// probe, as in many shooters); 9 traces at most every ProbeInterval seconds, nothing per frame. A reverb submix send
// can be added later on top without changing callers.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochGunAudio.generated.h"

struct FKochGunSounds;

UCLASS()
class KOCHSIMULATOR_API UKochGunAudioSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:

	/** Plays one shot at Muzzle. Owner: the shooting pawn (per-owner sound concurrency, enclosure probe origin). */
	void PlayShot(const FKochGunSounds& Sounds, const FVector& Muzzle, AActor* Owner);

	/** 0 = open air, 1 = closed room around Location. Cached while the shooter stays near the last probe. */
	float GetEnclosure(const FVector& Location);

	/** Probe range (cm): surfaces further away count as open air. */
	static constexpr float ProbeRange = 1500.0f;

	/** A cached probe is reused within this distance (cm) and time (s). */
	static constexpr float ProbeReuseDistance = 150.0f;
	static constexpr float ProbeInterval = 0.4f;

protected:

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:

	float ProbeEnclosure(const FVector& Location) const;

	FVector LastProbeLocation = FVector::ZeroVector;
	double LastProbeTime = -1.0;
	float LastEnclosure = 0.0f;
};
