// Project settings for the game shell (Project Settings > Game > KOCH UI): which maps the menu loads and the story,
// backdrop and audio assets the UI uses. Defaults point at the assets made by Scripts/Unreal/story/setup_story_ui.py.
// Read by the main menu, pause menu, story flow, Ink dialogue and audio settings. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "KochUISettings.generated.h"

class UWorld;
class UTexture2D;
class USoundClass;
class USoundBase;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "KOCH UI"))
class KOCHSIMULATOR_API UKochUISettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UKochUISettings();

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	/** Map with the main menu (Esc > Main Menu, end of the prologue). */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> MainMenuMap;

	/** Map that Play loads; the story flow (intro card, objectives, end card) runs only there. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> PrologueMap;

	/** Full-screen still of the campus behind the main menu; optional (a dark KOCH plate otherwise). */
	UPROPERTY(Config, EditAnywhere, Category = "Menu")
	TSoftObjectPtr<UTexture2D> MenuBackdrop;

	/** Compiled Ink story (UInkpotStoryAsset) with one knot per story event, e.g. gate_refused for "Gate.Refused". */
	UPROPERTY(Config, EditAnywhere, Category = "Story", meta = (AllowedClasses = "/Script/Inkpot.InkpotStoryAsset"))
	TSoftObjectPtr<UObject> PrologueStory;

	/** Volume sliders: Effects drive the default sound class (every sound without a class), these two their own. */
	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	TSoftObjectPtr<USoundClass> MusicSoundClass;

	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	TSoftObjectPtr<USoundClass> VoiceSoundClass;

	/** Sounds Ink lines name with #sfx:<name> / #pre:<name> (PA chime, radio squelch). */
	UPROPERTY(Config, EditAnywhere, Category = "Story")
	TMap<FName, TSoftObjectPtr<USoundBase>> NarrativeSounds;

	/** Recorded lines named by #voice:<asset> live here (/Game/.../VO/<asset>); missing ones are skipped. */
	UPROPERTY(Config, EditAnywhere, Category = "Story", meta = (ContentDir))
	FDirectoryPath VoiceFolder;

	/** Opening scene played before the prologue (skippable); without it the intro card shows instead. */
	UPROPERTY(Config, EditAnywhere, Category = "Story", meta = (AllowedClasses = "/Script/LevelSequence.LevelSequence"))
	TSoftObjectPtr<UObject> OpeningSequence;

	/** Menu hover and click sounds (Effects volume). */
	UPROPERTY(Config, EditAnywhere, Category = "Menu")
	TSoftObjectPtr<USoundBase> UIHoverSound;

	UPROPERTY(Config, EditAnywhere, Category = "Menu")
	TSoftObjectPtr<USoundBase> UIClickSound;
};
