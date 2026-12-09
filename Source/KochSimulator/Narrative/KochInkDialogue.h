// Plays Ink dialogue knots as subtitle sequences through UKochNarrativeSubsystem::ShowSubtitle.
// Story event "Gate.Refused" plays knot gate_refused. Ink tags per line: #speaker:NAME, #dur:SECONDS, #event:Story.Name.
// Uses the Inkpot plugin when the build has it (KOCH_WITH_INKPOT) and the story asset exists; otherwise a placeholder
// line per known knot. Source: Narrative/Ink/Prologue.ink (repo root), imported by Scripts/Unreal/story/import_ink.py.
// Owned by UKochStoryFlowSubsystem. Owner: R4 story.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "KochInkDialogue.generated.h"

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
	};

	bool CollectInkLines(const FString& Knot, TArray<FLine>& OutLines);
	bool CollectFallbackLines(const FString& Knot, TArray<FLine>& OutLines) const;
	void ShowNext();

	/** UInkpotStory* when Inkpot is in the build (kept as UObject so this header compiles without the plugin). */
	UPROPERTY(Transient)
	TObjectPtr<UObject> Story;

	TSet<FString> Knots;
	TArray<FLine> Queue;
	int32 NextLine = 0;
	FTimerHandle LineTimer;
	TWeakObjectPtr<UWorld> World;
};
