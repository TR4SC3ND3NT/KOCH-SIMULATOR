// See KochVoice.h.

#include "Combat/KochVoice.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

namespace
{
	const FName VoiceHeadBone("head");
}

bool UKochVoiceSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochVoiceSubsystem::Prune()
{
	const double Now = GetWorld()->GetTimeSeconds();
	Active.RemoveAll([Now](const FVoice& Voice)
	{
		const UAudioComponent* Audio = Voice.Audio.Get();
		return !Voice.Speaker.IsValid() || !Audio || !Audio->IsPlaying() || Now > Voice.EndTime;
	});
	if (LastLine.Num() > 64)
	{
		for (auto It = LastLine.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
	}
}

int32 UKochVoiceSubsystem::GetNumActive()
{
	Prune();
	return Active.Num();
}

void UKochVoiceSubsystem::Silence(const AActor* Speaker)
{
	for (int32 Index = Active.Num() - 1; Index >= 0; --Index)
	{
		if (Active[Index].Speaker.Get() == Speaker)
		{
			if (UAudioComponent* Audio = Active[Index].Audio.Get())
			{
				Audio->FadeOut(0.04f, 0.0f);
			}
			Active.RemoveAtSwap(Index, EAllowShrinking::No);
		}
	}
}

float UKochVoiceSubsystem::Speak(AActor* Speaker, const UKochVoiceSet* Set, EKochVoiceCue Cue, float Pitch)
{
	const FKochVoiceLines* Lines = Set ? Set->Lines.Find(Cue) : nullptr;
	if (!Speaker || !Lines || Lines->Sounds.IsEmpty())
	{
		return 0.0f;
	}

	Prune();

	// his own line: cut it only for something more urgent
	for (int32 Index = 0; Index < Active.Num(); ++Index)
	{
		if (Active[Index].Speaker.Get() == Speaker)
		{
			if (Active[Index].Cue >= Cue)
			{
				return 0.0f;
			}
			Silence(Speaker);
			break;
		}
	}

	// world cap: cut the least urgent other voice if it ranks below this one
	if (Active.Num() >= MaxVoices)
	{
		int32 Weakest = INDEX_NONE;
		for (int32 Index = 0; Index < Active.Num(); ++Index)
		{
			if (Active[Index].Cue < Cue && (Weakest == INDEX_NONE || Active[Index].Cue < Active[Weakest].Cue))
			{
				Weakest = Index;
			}
		}
		if (Weakest == INDEX_NONE)
		{
			return 0.0f;
		}
		if (UAudioComponent* Audio = Active[Weakest].Audio.Get())
		{
			Audio->FadeOut(0.06f, 0.0f);
		}
		Active.RemoveAtSwap(Weakest, EAllowShrinking::No);
	}

	// random line, not the one he said last
	const TWeakObjectPtr<USoundBase>* Last = LastLine.Find(Speaker);
	int32 Pick = FMath::RandHelper(Lines->Sounds.Num());
	if (Lines->Sounds.Num() > 1 && Last && Lines->Sounds[Pick].Get() == Last->Get())
	{
		Pick = (Pick + 1) % Lines->Sounds.Num();
	}
	USoundBase* Sound = Lines->Sounds[Pick];
	if (!Sound)
	{
		return 0.0f;
	}

	const ACharacter* Character = Cast<ACharacter>(Speaker);
	USceneComponent* Mouth = Character ? Character->GetMesh() : Speaker->GetRootComponent();
	const bool bHasHead = Character && Character->GetMesh() && Character->GetMesh()->GetBoneIndex(VoiceHeadBone) != INDEX_NONE;
	UAudioComponent* Audio = UGameplayStatics::SpawnSoundAttached(Sound, Mouth, bHasHead ? VoiceHeadBone : NAME_None, FVector::ZeroVector,
		EAttachLocation::SnapToTarget, true, Set->Volume, Pitch);
	if (!Audio)
	{
		return 0.0f;
	}

	const float Duration = Sound->GetDuration() / FMath::Max(Pitch, 0.1f);
	FVoice& Voice = Active.AddDefaulted_GetRef();
	Voice.Speaker = Speaker;
	Voice.Audio = Audio;
	Voice.Cue = Cue;
	Voice.EndTime = GetWorld()->GetTimeSeconds() + Duration;
	Voice.Sound = Sound;
	LastLine.Add(Speaker, Sound);
	return Duration;
}
