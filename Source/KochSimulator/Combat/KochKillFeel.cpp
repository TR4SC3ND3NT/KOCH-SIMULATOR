// See KochKillFeel.h. Hit-stop as in most action games (DOOM's glory-kill freezes, fighting games): a few frames of near-pause.

#include "Combat/KochKillFeel.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
	USoundBase* LoadKillFeelSound(const TCHAR* Path)
	{
		const FSoftObjectPath Soft(Path);
		return FPackageName::DoesPackageExist(Soft.GetLongPackageName()) ? Cast<USoundBase>(Soft.TryLoad()) : nullptr;
	}
}

bool UKochKillFeelSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochKillFeelSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	// loaded up front: the first kill must not hitch
	HeadshotCrunch = LoadKillFeelSound(TEXT("/Game/KochSimulator/Combat/Audio/A_HeadshotCrunch.A_HeadshotCrunch"));
	HeavyFall = LoadKillFeelSound(TEXT("/Game/KochSimulator/Combat/Audio/A_BodyFallHeavy.A_BodyFallHeavy"));
}

void UKochKillFeelSubsystem::Deinitialize()
{
	if (bFrozen)
	{
		EndFreeze();
	}
	Super::Deinitialize();
}

void UKochKillFeelSubsystem::OnKill(const AActor* Victim, const FKochDamageInfo& Info)
{
	UWorld* World = GetWorld();
	const bool bByPlayer = Info.Instigator && Info.Instigator->IsLocalPlayerController();

	if (Info.IsHeadshot() && HeadshotCrunch)
	{
		// the shooter hears it close, as if it were in his own chest; anyone else's headshot is just a sound in the world
		const float Pitch = FMath::FRandRange(0.92f, 1.08f);
		if (bByPlayer)
		{
			UGameplayStatics::PlaySound2D(World, HeadshotCrunch, 0.8f, Pitch);
		}
		else
		{
			UGameplayStatics::PlaySoundAtLocation(World, HeadshotCrunch, Info.HitLocation, 1.0f, Pitch);
		}
	}

	// a headshot kill is worth a beat of slow motion; otherwise (or while the beat cools down) the short freeze
	const double Now = FPlatformTime::Seconds();
	if (Info.IsHeadshot() && bByPlayer && !bFrozen && Now >= NextBeatTime)
	{
		PlayBeat(Info);
		return;
	}
	if (!bByPlayer || bFrozen || Now < NextFreezeTime)
	{
		return;
	}

	// already in slow motion or paused by someone else: leave time alone
	SavedDilation = UGameplayStatics::GetGlobalTimeDilation(World);
	if (SavedDilation < 0.5f)
	{
		return;
	}

	bFrozen = true;
	NextFreezeTime = Now + FreezeGap;
	UGameplayStatics::SetGlobalTimeDilation(World, FreezeDilation);
	// timers run on dilated time: FreezeSeconds of real time is FreezeSeconds * FreezeDilation of game time
	World->GetTimerManager().SetTimer(FreezeTimer, this, &UKochKillFeelSubsystem::EndFreeze, FreezeSeconds * FreezeDilation, false);
}

void UKochKillFeelSubsystem::EndFreeze()
{
	bFrozen = false;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FreezeTimer);
		UGameplayStatics::SetGlobalTimeDilation(World, SavedDilation);
	}
}

void UKochKillFeelSubsystem::PlayBeat(const FKochDamageInfo& Info)
{
	UWorld* World = GetWorld();
	const double Now = FPlatformTime::Seconds();
	if (!World || !Info.Instigator || !Info.Instigator->IsLocalPlayerController() || Now < NextBeatTime)
	{
		return;
	}
	// a freeze in progress hands over to the beat; someone else's slow motion is left alone
	const float Current = UGameplayStatics::GetGlobalTimeDilation(World);
	if (!bFrozen)
	{
		if (Current < 0.5f)
		{
			return;
		}
		SavedDilation = Current;
	}
	bFrozen = true;
	NextBeatTime = Now + BeatGap;
	NextFreezeTime = Now + BeatSeconds + FreezeGap;
	UGameplayStatics::SetGlobalTimeDilation(World, BeatDilation);
	// timers run on dilated time
	World->GetTimerManager().SetTimer(FreezeTimer, this, &UKochKillFeelSubsystem::EndFreeze, BeatSeconds * BeatDilation, false);
}

void UKochKillFeelSubsystem::PlayBodyFall(const FVector& Location) const
{
	if (HeavyFall)
	{
		UGameplayStatics::PlaySoundAtLocation(GetWorld(), HeavyFall, Location, 1.0f, FMath::FRandRange(0.9f, 1.05f));
	}
}
