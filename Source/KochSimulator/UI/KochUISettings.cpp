// See KochUISettings.h.

#include "UI/KochUISettings.h"

UKochUISettings::UKochUISettings()
{
	MainMenuMap = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/KochSimulator/Maps/L_MainMenu.L_MainMenu")));
	PrologueMap = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/KochSimulator/Maps/L_GreyboxTest.L_GreyboxTest")));
	MenuBackdrop = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/KochSimulator/UI/Menu/T_MenuBackdrop.T_MenuBackdrop")));
	PrologueStory = TSoftObjectPtr<UObject>(FSoftObjectPath(TEXT("/Game/KochSimulator/Narrative/Ink/INK_Prologue.INK_Prologue")));
	MusicSoundClass = TSoftObjectPtr<USoundClass>(FSoftObjectPath(TEXT("/Game/KochSimulator/Audio/SC_Music.SC_Music")));
	VoiceSoundClass = TSoftObjectPtr<USoundClass>(FSoftObjectPath(TEXT("/Game/KochSimulator/Audio/SC_Voice.SC_Voice")));
	// made by Scripts/Unreal/story/make_narrative_sounds.py
	NarrativeSounds.Add(TEXT("pa_chime"), TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/KochSimulator/Audio/Narrative/S_PA_Chime.S_PA_Chime"))));
	NarrativeSounds.Add(TEXT("radio_on"), TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/KochSimulator/Audio/Narrative/S_Radio_On.S_Radio_On"))));
	NarrativeSounds.Add(TEXT("radio_off"), TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/KochSimulator/Audio/Narrative/S_Radio_Off.S_Radio_Off"))));
	VoiceFolder.Path = TEXT("/Game/KochSimulator/Audio/VO");
	OpeningSequence = TSoftObjectPtr<UObject>(FSoftObjectPath(TEXT("/Game/KochSimulator/Narrative/LS_Opening.LS_Opening")));
	UIHoverSound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/KochSimulator/Audio/Narrative/S_UI_Hover.S_UI_Hover")));
	UIClickSound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/KochSimulator/Audio/Narrative/S_UI_Click.S_UI_Click")));
}
