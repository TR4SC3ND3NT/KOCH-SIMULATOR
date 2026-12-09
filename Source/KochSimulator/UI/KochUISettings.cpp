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
}
