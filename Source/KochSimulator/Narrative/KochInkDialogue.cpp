// See KochInkDialogue.h.

#include "Narrative/KochInkDialogue.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "UI/KochUISettings.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "KochSimulator.h"

#if KOCH_WITH_INKPOT
#include "Asset/InkpotStoryAsset.h"
#include "Inkpot/Inkpot.h"
#include "Inkpot/InkpotStory.h"
#endif

#define LOCTEXT_NAMESPACE "KochInkDialogue"

namespace
{
	constexpr float InkLineGap = 0.35f; // s of silence between two lines

#if KOCH_WITH_INKPOT
	/** Knot names = keys of the named-content object that ends the compiled root container. */
	void InkReadKnotNames(const FString& CompiledJson, TSet<FString>& OutKnots)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(CompiledJson);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			return;
		}
		const TArray<TSharedPtr<FJsonValue>>* RootArray = nullptr;
		if (!Root->TryGetArrayField(TEXT("root"), RootArray) || RootArray->IsEmpty())
		{
			return;
		}
		const TSharedPtr<FJsonObject>* Named = nullptr;
		if (RootArray->Last().IsValid() && RootArray->Last()->TryGetObject(Named))
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : (*Named)->Values)
			{
				// "#f" flags and "global decl" are not knots
				if (!Entry.Key.StartsWith(TEXT("#")) && !Entry.Key.Contains(TEXT(" ")))
				{
					OutKnots.Add(Entry.Key);
				}
			}
		}
	}
#endif
}

FString UKochInkDialogue::KnotForEvent(FName EventName)
{
	return EventName.ToString().ToLower().Replace(TEXT("."), TEXT("_"));
}

void UKochInkDialogue::Start(UWorld* InWorld)
{
	World = InWorld;
#if KOCH_WITH_INKPOT
	UInkpotStoryAsset* Asset = Cast<UInkpotStoryAsset>(GetDefault<UKochUISettings>()->PrologueStory.LoadSynchronous());
	UInkpot* InkpotSubsystem = GEngine ? GEngine->GetEngineSubsystem<UInkpot>() : nullptr;
	if (!Asset || !InkpotSubsystem)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Ink story %s not found; dialogue uses placeholder lines (run Scripts/Unreal/story/import_ink.py)."),
			*GetDefault<UKochUISettings>()->PrologueStory.ToString());
		return;
	}
	UInkpotStory* InkStory = InkpotSubsystem->BeginStory(Asset);
	if (!InkStory || !InkStory->IsValid())
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Ink story %s did not start; dialogue uses placeholder lines."), *Asset->GetName());
		return;
	}
	Story = InkStory;
	InkReadKnotNames(Asset->GetCompiledJSON(), Knots);
#else
	UE_LOG(LogKochSimulator, Log, TEXT("Built without Inkpot; dialogue uses placeholder lines."));
#endif
}

void UKochInkDialogue::Shutdown()
{
	Stop();
#if KOCH_WITH_INKPOT
	if (UInkpotStory* InkStory = Cast<UInkpotStory>(Story))
	{
		if (UInkpot* InkpotSubsystem = GEngine ? GEngine->GetEngineSubsystem<UInkpot>() : nullptr)
		{
			InkpotSubsystem->EndStory(InkStory);
		}
	}
#endif
	Story = nullptr;
	Knots.Reset();
}

bool UKochInkDialogue::PlayForEvent(FName EventName)
{
	return PlayKnot(KnotForEvent(EventName));
}

bool UKochInkDialogue::HasKnot(const FString& Knot) const
{
	if (Story)
	{
		return Knots.Contains(Knot);
	}
	TArray<FLine> Unused;
	return CollectFallbackLines(Knot, Unused);
}

bool UKochInkDialogue::PlayKnot(const FString& Knot)
{
	TArray<FLine> Lines;
	const bool bFound = Story ? CollectInkLines(Knot, Lines) : CollectFallbackLines(Knot, Lines);
	if (!bFound || Lines.IsEmpty())
	{
		return false;
	}
	Stop();
	// resolve sounds now (small assets, loaded once) so no line loads anything mid-sequence; KeepAlive holds them for GC
	for (FLine& Line : Lines)
	{
		Line.SfxSound = FindSound(Line.Sfx);
		Line.PreSound = FindSound(Line.PreSfx);
		Line.VoiceSound = FindVoice(Line.Voice);
		for (USoundBase* Sound : { Line.SfxSound, Line.PreSound, Line.VoiceSound })
		{
			if (Sound)
			{
				KeepAlive.AddUnique(Sound);
			}
		}
	}
	Queue = MoveTemp(Lines);
	NextLine = 0;
	bPrePlayed = false;
	ShowNext();
	return true;
}

void UKochInkDialogue::Stop()
{
	if (UWorld* LiveWorld = World.Get())
	{
		LiveWorld->GetTimerManager().ClearTimer(LineTimer);
	}
	Queue.Reset();
	NextLine = 0;
	bPrePlayed = false;
}

USoundBase* UKochInkDialogue::FindSound(FName Name) const
{
	const TSoftObjectPtr<USoundBase>* Entry = Name.IsNone() ? nullptr : GetDefault<UKochUISettings>()->NarrativeSounds.Find(Name);
	return Entry ? Entry->LoadSynchronous() : nullptr;
}

USoundBase* UKochInkDialogue::FindVoice(FName Asset) const
{
	if (Asset.IsNone())
	{
		return nullptr;
	}
	const FString Name = Asset.ToString();
	const FString Path = GetDefault<UKochUISettings>()->VoiceFolder.Path / Name + TEXT(".") + Name;
	return LoadObject<USoundBase>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
}

bool UKochInkDialogue::CollectInkLines(const FString& Knot, TArray<FLine>& OutLines)
{
#if KOCH_WITH_INKPOT
	UInkpotStory* InkStory = Cast<UInkpotStory>(Story);
	if (!InkStory || !Knots.Contains(Knot))
	{
		return false;
	}
	InkStory->ChoosePath(Knot);
	// a knot is a short linear exchange; the cap guards against a script that loops forever
	for (int32 Guard = 0; Guard < 64 && InkStory->CanContinue(); ++Guard)
	{
		const FString Text = InkStory->Continue().TrimStartAndEnd();
		FLine Line;
		for (const FString& RawTag : InkStory->GetCurrentTags())
		{
			FString Key, Value;
			if (RawTag.TrimStartAndEnd().Split(TEXT(":"), &Key, &Value))
			{
				Key = Key.TrimStartAndEnd().ToLower();
				Value = Value.TrimStartAndEnd();
				if (Key == TEXT("speaker"))
				{
					Line.Speaker = FText::FromString(Value);
				}
				else if (Key == TEXT("dur"))
				{
					Line.Seconds = FCString::Atof(*Value);
				}
				else if (Key == TEXT("event"))
				{
					Line.Event = FName(*Value);
				}
				else if (Key == TEXT("sfx"))
				{
					Line.Sfx = FName(*Value);
				}
				else if (Key == TEXT("pre"))
				{
					Line.PreSfx = FName(*Value);
				}
				else if (Key == TEXT("voice"))
				{
					Line.Voice = FName(*Value);
				}
			}
		}
		if (!Text.IsEmpty() || !Line.Event.IsNone())
		{
			Line.Text = FText::FromString(Text);
			OutLines.Add(MoveTemp(Line));
		}
	}
	if (InkStory->HasChoices())
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Ink knot %s offers choices; the subtitle player shows linear lines only."), *Knot);
	}
	return true;
#else
	return false;
#endif
}

bool UKochInkDialogue::CollectFallbackLines(const FString& Knot, TArray<FLine>& OutLines) const
{
	// builds or maps without the Ink story: the alarm announcement only (the gate encounter speaks its own lines)
	if (Knot == TEXT("pa_alarm"))
	{
		FLine Line;
		Line.Speaker = LOCTEXT("PaSpeaker", "KOCH PA");
		Line.Text = LOCTEXT("PaAlarm", "Attention. Security breach on campus. All staff remain inside the buildings until further notice.");
		Line.PreSfx = TEXT("pa_chime");
		OutLines.Add(MoveTemp(Line));
		return true;
	}
	return false;
}

void UKochInkDialogue::ShowNext()
{
	UWorld* LiveWorld = World.Get();
	if (!LiveWorld || !Queue.IsValidIndex(NextLine))
	{
		Queue.Reset();
		return;
	}
	// a lead-in sound (PA chime, radio squelch) plays first; the line follows when it ends
	const FLine& Line = Queue[NextLine];
	if (Line.PreSound && !bPrePlayed)
	{
		bPrePlayed = true;
		UGameplayStatics::PlaySound2D(LiveWorld, Line.PreSound);
		LiveWorld->GetTimerManager().SetTimer(LineTimer, this, &UKochInkDialogue::ShowNext, FMath::Max(Line.PreSound->GetDuration(), 0.1f), false);
		return;
	}
	bPrePlayed = false;
	ShowLine();
}

void UKochInkDialogue::ShowLine()
{
	UWorld* LiveWorld = World.Get();
	UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(LiveWorld);
	if (!LiveWorld || !Narrative || !Queue.IsValidIndex(NextLine))
	{
		Queue.Reset();
		return;
	}
	// copy: the line's event below may start another knot, which replaces the queue
	const FLine Line = Queue[NextLine++];
	float Seconds = Line.Seconds;
	if (Line.SfxSound)
	{
		UGameplayStatics::PlaySound2D(LiveWorld, Line.SfxSound);
	}
	if (Line.VoiceSound)
	{
		UGameplayStatics::PlaySound2D(LiveWorld, Line.VoiceSound);
	}
	if (!Line.Text.IsEmpty())
	{
		if (Seconds <= 0.0f)
		{
			Seconds = UKochNarrativeSubsystem::ReadingTime(Line.Text);
		}
		if (Line.VoiceSound)
		{
			Seconds = FMath::Max(Seconds, Line.VoiceSound->GetDuration());
		}
		Narrative->ShowSubtitle(Line.Speaker, Line.Text, Seconds);
	}
	if (Queue.IsValidIndex(NextLine))
	{
		LiveWorld->GetTimerManager().SetTimer(LineTimer, this, &UKochInkDialogue::ShowNext, FMath::Max(Seconds, 0.1f) + InkLineGap, false);
	}
	else
	{
		Queue.Reset();
	}
	if (!Line.Event.IsNone())
	{
		Narrative->NotifyStoryEvent(Line.Event);
	}
}

#undef LOCTEXT_NAMESPACE
