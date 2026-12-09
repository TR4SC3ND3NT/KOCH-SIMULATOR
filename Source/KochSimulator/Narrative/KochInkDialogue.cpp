// See KochInkDialogue.h.

#include "Narrative/KochInkDialogue.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "UI/KochUISettings.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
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
	const FString Knot = KnotForEvent(EventName);
	TArray<FLine> Lines;
	const bool bFound = Story ? CollectInkLines(Knot, Lines) : CollectFallbackLines(Knot, Lines);
	if (!bFound || Lines.IsEmpty())
	{
		return false;
	}
	Stop();
	Queue = MoveTemp(Lines);
	NextLine = 0;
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
	// same beats as Narrative/Ink/Prologue.ink, for builds or maps without the Ink story
	const FText Guard = LOCTEXT("Guard", "GUARD");
	if (Knot == TEXT("gate_refused"))
	{
		OutLines.Add({ LOCTEXT("Turnstile", "TURNSTILE"), LOCTEXT("GateRefused1", "TODO_LORE: the turnstile refuses entry (mask)."), 0.0f, NAME_None });
		OutLines.Add({ Guard, LOCTEXT("GateRefused2", "TODO_LORE: the guard steps out of the booth and calls out."), 0.0f, NAME_None });
		return true;
	}
	if (Knot == TEXT("gate_questioning"))
	{
		OutLines.Add({ Guard, LOCTEXT("GateQuestion1", "TODO_LORE: the guard questions the hero about the mask."), 0.0f, NAME_None });
		return true;
	}
	return false;
}

void UKochInkDialogue::ShowNext()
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
	if (!Line.Text.IsEmpty())
	{
		if (Seconds <= 0.0f)
		{
			Seconds = UKochNarrativeSubsystem::ReadingTime(Line.Text);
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
