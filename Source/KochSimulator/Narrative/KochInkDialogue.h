// Plays Ink dialogue knots as subtitle sequences through UKochNarrativeSubsystem::ShowSubtitle, with optional sounds.
// Ink tags per line: #speaker:NAME, #dur:SECONDS, #event:Story.Name, #sfx:<sound> (plays with the line),
// #pre:<sound> (plays first, the line follows when it ends), #voice:<asset> (recorded line in UKochUISettings::VoiceFolder;
// the line stays up at least as long as it). Sound names map to assets in UKochUISettings::NarrativeSounds.
// Uses the Inkpot plugin when the build has it (KOCH_WITH_INKPOT) and the story asset exists; otherwise a placeholder
// line per known knot. Source: Narrative/Ink/Prologue.ink (repo root), imported by Scripts/Unreal/story/import_ink.py.
// Owned by UKochStoryFlowSubsystem; UKochAnnouncerSubsystem plays PA/radio knots through it. Owner: R4 story.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "KochInkDialogue.generated.h"

class USoundBase;

UCLASS()
class KOCHSIMULATOR_API UKochInkDialogue : public UObject
{
	GENERATED_BODY()

public:
	/** Loads and begins the story (UKochUISettings::PrologueStory). Safe to call without Inkpot. */
	void Start(UWorld* InWorld);

	/** Ends the Ink story and stops any line sequence. */
	void Shutdown();

	/** Plays the knot named after a story event ("Gate.Refused" -> "gate_refused"); false if there is none. */
	bool PlayForEvent(FName EventName);

	/** Plays a knot by name, replacing what is playing; false if the story has no such knot. */
	bool PlayKnot(const FString& Knot);

	/** True if the story (or the placeholder table) has the knot. */
	bool HasKnot(const FString& Knot) const;

	/** A sequence is running (its last line may still be on screen afterwards). */
	bool IsPlaying() const { return !Queue.IsEmpty(); }

	/** Stops the current sequence (the line on screen times out by itself). */
	void Stop();

	/** "Gate.Refused" -> "gate_refused". */
	static FString KnotForEvent(FName EventName);

private:
	struct FLine
	{
		FText Speaker;
		FText Text;
		float Seconds = 0.0f;
		FName Event;
		FName Sfx;
		FName PreSfx;
		FName Voice;
		// resolved by PlayKnot, kept alive by KeepAlive
		USoundBase* SfxSound = nullptr;
		USoundBase* PreSound = nullptr;
		USoundBase* VoiceSound = nullptr;
	};

	bool CollectInkLines(const FString& Knot, TArray<FLine>& OutLines);
	bool CollectFallbackLines(const FString& Knot, TArray<FLine>& OutLines) const;
	void ShowNext();
	void ShowLine();
	USoundBase* FindSound(FName Name) const;
	USoundBase* FindVoice(FName Asset) const;

	/** UInkpotStory* when Inkpot is in the build (kept as UObject so this header compiles without the plugin). */
	UPROPERTY(Transient)
	TObjectPtr<UObject> Story;

	/** Sounds of the knots played so far (a handful of short clips) */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> KeepAlive;

	TSet<FString> Knots;
	bool bPrePlayed = false;
	TArray<FLine> Queue;
	int32 NextLine = 0;
	FTimerHandle LineTimer;
	TWeakObjectPtr<UWorld> World;
};
