// See KochGameUserSettings.h.

#include "UI/KochGameUserSettings.h"
#include "UI/KochUISettings.h"
#include "UI/KochMacFullScreen.h"
#include "AudioDevice.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/AudioSettings.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "KochSimulator.h"

FKochSettingsApplied UKochGameUserSettings::OnApplied;

UKochGameUserSettings::UKochGameUserSettings()
{
}

UKochGameUserSettings* UKochGameUserSettings::Get()
{
	if (UKochGameUserSettings* Settings = GEngine ? Cast<UKochGameUserSettings>(GEngine->GetGameUserSettings()) : nullptr)
	{
		return Settings;
	}
	static bool bWarned = false;
	if (!bWarned)
	{
		bWarned = true;
		UE_LOG(LogKochSimulator, Warning, TEXT("GameUserSettingsClassName is not KochGameUserSettings (DefaultEngine.ini); KOCH settings use the class defaults."));
	}
	return GetMutableDefault<UKochGameUserSettings>();
}

void UKochGameUserSettings::SetToDefaults()
{
	Super::SetToDefaults();
	FieldOfView = DesignFieldOfView;
	LookSensitivity = 1.0f;
	bInvertLookY = false;
	bSubtitles = true;
	SubtitleSize = 1;
	Brightness = 100.0f;
	bMotionBlur = true;
	bMacFullScreen = true;
	Upscaler = EKochUpscaler::TSR;
	RenderScale = DefaultRenderScale;
	MasterVolume = 1.0f;
	MusicVolume = 0.8f;
	EffectsVolume = 1.0f;
	VoiceVolume = 1.0f;
}

void UKochGameUserSettings::SaveSettings()
{
#if PLATFORM_MAC
	// a saved full-screen mode would make the next start switch inside the engine's blocking loop
	const EWindowMode::Type Mode = GetFullscreenMode();
	const int32 Confirmed = LastConfirmedFullscreenMode;
	FullscreenMode = LastConfirmedFullscreenMode = EWindowMode::Windowed;
	Super::SaveSettings();
	FullscreenMode = Mode;
	LastConfirmedFullscreenMode = Confirmed;
#else
	Super::SaveSettings();
#endif
}

void UKochGameUserSettings::SaveAll()
{
	UKochGameUserSettings* Koch = Get();
	UGameUserSettings* Engine = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (Engine)
	{
		Engine->SaveSettings();
	}
	if (Koch != Engine)
	{
		Koch->SaveConfig();
	}
}

float UKochGameUserSettings::GetVolume(EKochVolume Channel) const
{
	switch (Channel)
	{
	case EKochVolume::Master: return MasterVolume;
	case EKochVolume::Music: return MusicVolume;
	case EKochVolume::Effects: return EffectsVolume;
	case EKochVolume::Voice: return VoiceVolume;
	}
	return 1.0f;
}

void UKochGameUserSettings::SetVolume(EKochVolume Channel, float Value)
{
	Value = FMath::Clamp(Value, 0.0f, 1.0f);
	switch (Channel)
	{
	case EKochVolume::Master: MasterVolume = Value; break;
	case EKochVolume::Music: MusicVolume = Value; break;
	case EKochVolume::Effects: EffectsVolume = Value; break;
	case EKochVolume::Voice: VoiceVolume = Value; break;
	}
}

void UKochGameUserSettings::ApplyKochSettings(const UObject* WorldContextObject)
{
	// r.AntiAliasingMethod: 4 = TSR, 2 = TAA. Game-setting priority wins over the project default.
	if (IConsoleVariable* AntiAliasing = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod")))
	{
		AntiAliasing->Set(Upscaler == EKochUpscaler::TAA ? 2 : 4, ECVF_SetByGameSetting);
	}
	// on: the value the post-process quality level would set (BaseScalability.ini: 0, 3, 3, 4, 4); off: 0
	if (IConsoleVariable* MotionBlur = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlurQuality")))
	{
		static const int32 ScalabilityBlur[] = { 0, 3, 3, 4, 4 };
		const UGameUserSettings* Engine = GEngine ? GEngine->GetGameUserSettings() : nullptr;
		const int32 PostQuality = Engine ? FMath::Clamp(Engine->GetPostProcessingQuality(), 0, 4) : 3;
		MotionBlur->Set(bMotionBlur ? ScalabilityBlur[PostQuality] : 0, ECVF_SetByGameSetting);
	}
	if (GEngine)
	{
		GEngine->DisplayGamma = 2.2f * Brightness / 100.0f;
	}

	// the render scale lives in the engine settings object (ScalabilityQuality.ResolutionQuality); 0 = upscaler default
	if (UGameUserSettings* Engine = GEngine ? GEngine->GetGameUserSettings() : nullptr)
	{
		Engine->SetResolutionScaleValueEx(RenderScale);
		Engine->ApplyNonResolutionSettings();
	}

	if (UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr)
	{
		ApplyAudio(World);
	}
	KochMacFullScreen::Request(bMacFullScreen);
	OnApplied.Broadcast();
}

void UKochGameUserSettings::ApplyAudio(UWorld* World)
{
	if (FAudioDevice* Device = World->GetAudioDeviceRaw())
	{
		Device->SetTransientPrimaryVolume(MasterVolume);
	}

	if (!VolumeMix)
	{
		VolumeMix = NewObject<USoundMix>(this, TEXT("KochVolumeMix"), RF_Transient);
	}

	const UKochUISettings* UISettings = GetDefault<UKochUISettings>();
	const TPair<USoundClass*, float> Channels[] =
	{
		// Effects: the default sound class, i.e. every sound that names no class (all current SFX)
		{ Cast<USoundClass>(GetDefault<UAudioSettings>()->DefaultSoundClassName.TryLoad()), EffectsVolume },
		{ UISettings->MusicSoundClass.LoadSynchronous(), MusicVolume },
		{ UISettings->VoiceSoundClass.LoadSynchronous(), VoiceVolume },
	};
	for (const TPair<USoundClass*, float>& Channel : Channels)
	{
		if (Channel.Key)
		{
			MixedClasses.AddUnique(Channel.Key);
			UGameplayStatics::SetSoundMixClassOverride(World, VolumeMix, Channel.Key, Channel.Value, 1.0f, 0.0f, true);
		}
	}
	// pop first so repeated applies keep exactly one active push of the mix
	UGameplayStatics::PopSoundMixModifier(World, VolumeMix);
	UGameplayStatics::PushSoundMixModifier(World, VolumeMix);
}

USoundBase* UKochGameUserSettings::GetUISound(bool bClick)
{
	if (!bUISoundsLoaded)
	{
		bUISoundsLoaded = true;
		const UKochUISettings* UISettings = GetDefault<UKochUISettings>();
		UIHover = UISettings->UIHoverSound.LoadSynchronous();
		UIClick = UISettings->UIClickSound.LoadSynchronous();
	}
	return bClick ? UIClick : UIHover;
}
