// Adaptive score: four looping stems of one piece (ambient, tension, combat, boss) start together and crossfade by
// the site alert, the director's intensity and menace, and the boss fight; one-shot stingers mark story beats. Volume
// follows the Music slider (UKochUISettings::MusicSoundClass). Stems live in /Game/KochSimulator/Audio/Music (made by
// Scripts/Audio/make_music.py + Scripts/Unreal/story/import_music.py). 0.5 s timer, fades by AdjustVolume, no Tick.
// koch.Music 0 mutes it. Owner: R4 audio.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochMusicSubsystem.generated.h"

class UAudioComponent;
class USoundBase;

UCLASS()
class KOCHSIMULATOR_API UKochMusicSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	enum class EStem : uint8 { Ambient, Tension, Combat, Boss, Count };

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	void Update();
	void PlayStinger(FName Name) const;

	UFUNCTION()
	void HandleStoryEvent(FName EventName);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> Stems;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<USoundBase>> Stingers;

	float Levels[static_cast<int32>(EStem::Count)] = {};
	FTimerHandle UpdateTimer;
	bool bBoss = false;
	bool bOver = false; // prologue ended: everything fades out
};
