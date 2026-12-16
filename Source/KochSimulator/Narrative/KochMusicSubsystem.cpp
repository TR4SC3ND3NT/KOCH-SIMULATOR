// See KochMusicSubsystem.h. Vertical layering (all stems play in sync, only volumes move), the common adaptive-music
// technique for combat states; stems share tempo and length so they stay aligned when looped.

#include "Narrative/KochMusicSubsystem.h"
#include "AI/KochAlertSubsystem.h"
#include "AI/KochDirectorSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Narrative/KochStoryFlowSubsystem.h"
#include "UI/KochUISettings.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	TAutoConsoleVariable<int32> CVarKochMusic(
		TEXT("koch.Music"), 1,
		TEXT("1 = adaptive music in the story map; 0 = off."),
		ECVF_Default);

	constexpr float KochMusicUpdate = 0.5f;   // s
	constexpr float KochMusicFadeIn = 2.0f;   // s, a layer coming in
	constexpr float KochMusicFadeOut = 4.0f;  // s, a layer leaving (slower: the fight "settles")
	constexpr float KochMusicSilent = 0.001f; // AdjustVolume to 0 stops a component; keep it running just below hearing

	const TCHAR* KochMusicStemPaths[] = {
		TEXT("/Game/KochSimulator/Audio/Music/S_Music_Ambient.S_Music_Ambient"),
		TEXT("/Game/KochSimulator/Audio/Music/S_Music_Tension.S_Music_Tension"),
		TEXT("/Game/KochSimulator/Audio/Music/S_Music_Combat.S_Music_Combat"),
		TEXT("/Game/KochSimulator/Audio/Music/S_Music_Boss.S_Music_Boss"),
	};

	struct FKochStinger { const TCHAR* Event; const TCHAR* Path; };
	const FKochStinger KochMusicStingers[] = {
		{ TEXT("Gate.Won"),      TEXT("/Game/KochSimulator/Audio/Music/S_Sting_Resolve.S_Sting_Resolve") },
		{ TEXT("Alarm.Raised"),  TEXT("/Game/KochSimulator/Audio/Music/S_Sting_Alarm.S_Sting_Alarm") },
		{ TEXT("Hunter.Seen"),   TEXT("/Game/KochSimulator/Audio/Music/S_Sting_Hunter.S_Sting_Hunter") },
		{ TEXT("Boss.Phase2"),   TEXT("/Game/KochSimulator/Audio/Music/S_Sting_Alarm.S_Sting_Alarm") },
		{ TEXT("Boss.Defeated"), TEXT("/Game/KochSimulator/Audio/Music/S_Sting_Resolve.S_Sting_Resolve") },
	};
}

bool UKochMusicSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochMusicSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (CVarKochMusic.GetValueOnGameThread() == 0 || !UKochStoryFlowSubsystem::IsPrologueWorld(InWorld))
	{
		return;
	}
	USoundClass* MusicClass = GetDefault<UKochUISettings>()->MusicSoundClass.LoadSynchronous();
	int32 Found = 0;
	for (int32 i = 0; i < static_cast<int32>(EStem::Count); ++i)
	{
		USoundBase* Sound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(KochMusicStemPaths[i])).LoadSynchronous();
		UAudioComponent* Stem = nullptr;
		if (Sound)
		{
			// 2D, not tied to an actor, survives the player's respawn; the stems are looping waves
			Stem = UGameplayStatics::CreateSound2D(this, Sound, 1.0f, 1.0f, 0.0f, nullptr, false, false);
		}
		if (Stem)
		{
			if (MusicClass)
			{
				Stem->SoundClassOverride = MusicClass;
			}
			Stem->bIsUISound = false;
			Stem->Play(0.0f);
			Stem->SetVolumeMultiplier(KochMusicSilent);
			++Found;
		}
		Stems.Add(Stem);
	}
	for (const FKochStinger& Stinger : KochMusicStingers)
	{
		if (USoundBase* Sound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(Stinger.Path)).LoadSynchronous())
		{
			Stingers.Add(FName(Stinger.Event), Sound);
		}
	}
	if (Found == 0)
	{
		UE_LOG(LogKochSimulator, Log, TEXT("Music: no stems in /Game/KochSimulator/Audio/Music (run the music import)."));
		return;
	}
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->OnStoryEvent.AddUniqueDynamic(this, &UKochMusicSubsystem::HandleStoryEvent);
	}
	InWorld.GetTimerManager().SetTimer(UpdateTimer, this, &UKochMusicSubsystem::Update, KochMusicUpdate, true, 0.1f);
}

void UKochMusicSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(UpdateTimer);
	}
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->OnStoryEvent.RemoveDynamic(this, &UKochMusicSubsystem::HandleStoryEvent);
	}
	for (UAudioComponent* Stem : Stems)
	{
		if (Stem)
		{
			Stem->Stop();
			Stem->DestroyComponent();
		}
	}
	Stems.Reset();
	Super::Deinitialize();
}

void UKochMusicSubsystem::HandleStoryEvent(FName EventName)
{
	static const FName BossStart(TEXT("Boss.Start"));
	static const FName BossDefeated(TEXT("Boss.Defeated"));
	static const FName PrologueEnd(TEXT("Prologue.End"));
	if (EventName == BossStart)
	{
		bBoss = true;
	}
	else if (EventName == BossDefeated || EventName == FName(TEXT("Boss.Aborted")))
	{
		bBoss = false;
	}
	else if (EventName == PrologueEnd)
	{
		bOver = true;
	}
	PlayStinger(EventName);
	Update();
}

void UKochMusicSubsystem::PlayStinger(FName Name) const
{
	if (const TObjectPtr<USoundBase>* Sound = Stingers.Find(Name))
	{
		UGameplayStatics::PlaySound2D(this, *Sound);
	}
}

void UKochMusicSubsystem::Update()
{
	const UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this);
	const UKochDirectorSubsystem* Director = UKochDirectorSubsystem::Get(this);
	const EKochAlertLevel Level = Alert ? Alert->GetAlertLevel() : EKochAlertLevel::Calm;
	const float Intensity = Director ? Director->GetIntensity() : 0.0f;
	const float Menace = Director ? Director->GetMenace() : 0.0f;
	const bool bRelax = Director && Director->GetPacing() == EKochPacing::Relax;

	float Target[static_cast<int32>(EStem::Count)] = {};
	if (!bOver)
	{
		const bool bAlarm = Level == EKochAlertLevel::Alarm;
		const bool bUneasy = Level == EKochAlertLevel::Suspicious || Level == EKochAlertLevel::Search || Menace > 0.15f;
		Target[static_cast<int32>(EStem::Ambient)] = bBoss ? 0.0f : 0.6f;
		Target[static_cast<int32>(EStem::Tension)] = bBoss ? 0.0f : (bUneasy || bAlarm ? FMath::Clamp(0.5f + Menace, 0.0f, 1.0f) : 0.0f);
		Target[static_cast<int32>(EStem::Combat)] = (!bBoss && bAlarm && !bRelax) ? FMath::Clamp(0.45f + Intensity, 0.0f, 1.0f) : 0.0f;
		Target[static_cast<int32>(EStem::Boss)] = bBoss ? 1.0f : 0.0f;
	}
	for (int32 i = 0; i < Stems.Num(); ++i)
	{
		UAudioComponent* Stem = Stems[i];
		const float Wanted = FMath::Max(Target[i], KochMusicSilent);
		if (!Stem || FMath::IsNearlyEqual(Levels[i], Wanted, 0.05f))
		{
			continue;
		}
		Stem->AdjustVolume(Wanted > Levels[i] ? KochMusicFadeIn : KochMusicFadeOut, Wanted);
		Levels[i] = Wanted;
	}
}
