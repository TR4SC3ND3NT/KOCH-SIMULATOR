// One cutscene as data: its Level Sequence, the story event that starts it, subtitle lines, a caption and the event fired
// when it ends. UKochCinematicSubsystem finds every asset of this class under /Game/KochSimulator/Narrative (a cooked
// folder). Made by Scripts/Unreal/story/make_cinematics.py. Owner: R4 story; acting (the hero's body clips) R2.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "KochCinematicData.generated.h"

class ULevelSequence;

/** One subtitle line at a time in the sequence (s from its start). */
USTRUCT(BlueprintType)
struct FKochCinematicLine
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Line", meta = (ClampMin = 0, Units = "s"))
	float Time = 0.0f;

	/** <= 0: reading time from the line length (UKochNarrativeSubsystem::ReadingTime). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Line", meta = (Units = "s"))
	float Duration = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Line")
	FText Speaker;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Line", meta = (MultiLine = true))
	FText Line;
};

UCLASS(BlueprintType)
class KOCHSIMULATOR_API UKochCinematicData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Editor-script helper (UMovieScene::TagBinding is not exposed to Python): tags a root-level binding so
	 *  ALevelSequenceActor::SetBindingByTag can hand it a real actor at run time. Used by make_cinematics.py. */
	UFUNCTION(BlueprintCallable, Category = "Koch|Cinematic")
	static bool TagSequenceBinding(ULevelSequence* Sequence, FGuid BindingGuid, FName Tag);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic", meta = (AllowedClasses = "/Script/LevelSequence.LevelSequence"))
	TSoftObjectPtr<ULevelSequence> Sequence;

	/** Story event that starts it (e.g. "Prologue.Start", "Boss.Intro", "Prologue.End"). Searchable: the subsystem
	 *  indexes cutscenes from the asset registry without loading them. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AssetRegistrySearchable, Category = "Cinematic")
	FName TriggerEvent;

	/** Fired when it ends or is skipped (the save remembers it, so bOncePerRun cutscenes do not replay after Continue). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	FName FinishedEvent;

	/** Actor tag of a level marker (TargetPoint): the player is moved there first, where the sequence's hero stands and
	 *  its last shot ends at his eyes. None = the player stays where he is. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	FName PlayerMarkTag;

	/** Sequence binding tag that the real world actor of BindingSourceTag replaces (e.g. "Boss" -> the spawned boss). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	FName BindingTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	FName BindingSourceTag;

	/** The bound real actors die at the end (the gate guard): a lethal takedown from the player, so the encounter, kill
	 *  feed and corpse system treat it as his kill. Their AI is paused and their body plays the sequence's clips. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	bool bKillBoundAtEnd = false;

	/** With BindingSourceTag but no BindingTag: those real actors are hidden while a cutscene double acts, then put
	 *  here (feet, world cm; zero = where they are) facing BoundEndYaw before bKillBoundAtEnd applies. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	FVector BoundEndLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic", meta = (Units = "Degrees"))
	float BoundEndYaw = 0.0f;

	/** Keep the last frame instead of restoring the world (bound actors stay where the scene left them). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	bool bKeepEndState = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	TArray<FKochCinematicLine> Lines;

	/** Place / time caption, bottom left (empty = none). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	FText Caption;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic", meta = (Units = "s"))
	float CaptionTime = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic", meta = (Units = "s"))
	float CaptionDuration = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	bool bSkippable = true;

	/** Plays once per run (a Continue counts the save's events as this run). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	bool bOncePerRun = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	bool bLetterbox = true;

	/** From black at the start and back into play at the end (s; 0 = hard cut). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic", meta = (ClampMin = 0, Units = "s"))
	float FadeInSeconds = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic", meta = (ClampMin = 0, Units = "s"))
	float FadeOutSeconds = 0.4f;
};
