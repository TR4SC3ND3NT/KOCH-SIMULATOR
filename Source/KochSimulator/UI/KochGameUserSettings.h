// Player settings saved in GameUserSettings.ini: the engine's video settings (UGameUserSettings) plus KOCH's own
// (FOV, look sensitivity/invert, subtitles, volumes, anti-aliasing/upscaler, render scale).
// Engine needs [/Script/Engine.Engine] GameUserSettingsClassName=/Script/KochSimulator.KochGameUserSettings;
// without it Get() falls back to this class's default object so the menu still works. Owner: R4 UI.
// Used by UKochSettingsWidget (edits), AShooterPlayerController (applies), UKochLookInputModifier and the camera manager.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameUserSettings.h"
#include "KochGameUserSettings.generated.h"

class USoundClass;
class USoundMix;
class USoundBase;

UENUM()
enum class EKochUpscaler : uint8
{
	/** Temporal Super Resolution (project default). */
	TSR,
	/** Classic temporal AA: cheaper, softer when the render scale is below 100 %. */
	TAA
};

/** Volume channels of the settings menu. */
enum class EKochVolume : uint8 { Master, Music, Effects, Voice };

DECLARE_MULTICAST_DELEGATE(FKochSettingsApplied);

UCLASS()
class KOCHSIMULATOR_API UKochGameUserSettings : public UGameUserSettings
{
	GENERATED_BODY()

public:
	UKochGameUserSettings();

	/** The engine's settings object if it is this class, else this class's default object (config line missing). */
	static UKochGameUserSettings* Get();

	/** Broadcast after ApplyKochSettings (FOV, look and subtitle readers refresh). */
	static FKochSettingsApplied OnApplied;

	virtual void SetToDefaults() override;

	/** Mac: the engine always saves "windowed", full screen is KOCH's own switch (see KochMacFullScreen.h). */
	virtual void SaveSettings() override;

	bool GetMacFullScreen() const { return bMacFullScreen; }
	void SetMacFullScreen(bool bEnabled) { bMacFullScreen = bEnabled; }

	/** Applies upscaler/render scale and volumes now (audio needs a world for its device). */
	void ApplyKochSettings(const UObject* WorldContextObject);

	/** Saves both the engine and the KOCH settings (they are one object unless the config line is missing). */
	static void SaveAll();

	/** Menu hover (false) or click (true) sound, loaded once and kept by this settings object; null if missing. */
	USoundBase* GetUISound(bool bClick);

	float GetFieldOfView() const { return FieldOfView; }
	void SetFieldOfView(float Degrees) { FieldOfView = FMath::Clamp(Degrees, MinFieldOfView, MaxFieldOfView); }

	float GetLookSensitivity() const { return LookSensitivity; }
	void SetLookSensitivity(float Scale) { LookSensitivity = FMath::Clamp(Scale, 0.1f, 4.0f); }

	bool GetInvertLookY() const { return bInvertLookY; }
	void SetInvertLookY(bool bInvert) { bInvertLookY = bInvert; }

	bool GetSubtitlesEnabled() const { return bSubtitles; }
	void SetSubtitlesEnabled(bool bEnabled) { bSubtitles = bEnabled; }

	/** 0 small, 1 medium, 2 large. */
	int32 GetSubtitleSize() const { return SubtitleSize; }
	void SetSubtitleSize(int32 Size) { SubtitleSize = FMath::Clamp(Size, 0, 2); }

	/** Percent of the default display gamma (2.2): above 100 brightens dark scenes. */
	float GetBrightness() const { return Brightness; }
	void SetBrightness(float Percent) { Brightness = FMath::Clamp(Percent, 70.0f, 130.0f); }

	bool GetMotionBlur() const { return bMotionBlur; }
	void SetMotionBlur(bool bEnabled) { bMotionBlur = bEnabled; }

	EKochUpscaler GetUpscaler() const { return Upscaler; }
	void SetUpscaler(EKochUpscaler Value) { Upscaler = Value; }

	/** Percent of the output resolution that is rendered; 0 = engine default for the upscaler. */
	float GetRenderScale() const { return RenderScale; }
	void SetRenderScale(float Percent) { RenderScale = Percent <= 0.0f ? 0.0f : FMath::Clamp(Percent, 50.0f, 100.0f); }

	float GetVolume(EKochVolume Channel) const;
	void SetVolume(EKochVolume Channel, float Value);

	/** Fresh settings and the menu's Reset. Mac (integrated GPUs): High preset (trimmed in Config/Mac/MacScalability.ini)
	 *  at 75 % render resolution, measured with Scripts/Unreal/perf_ab.py; elsewhere Epic and the upscaler's own scale. */
	static constexpr int32 DefaultQualityLevel = PLATFORM_MAC ? 2 : 3;
	static constexpr float DefaultRenderScale = PLATFORM_MAC ? 75.0f : 0.0f;

	/** Hip-fire horizontal FOV the camera rig is authored for (the stance component's hip FOV), degrees. */
	static constexpr float DesignFieldOfView = 90.0f;
	static constexpr float MinFieldOfView = 70.0f;
	static constexpr float MaxFieldOfView = 110.0f;

protected:
	/** Horizontal FOV at hip, degrees; ADS zoom keeps its ratio (see AKochSimulatorCameraManager). */
	UPROPERTY(Config)
	float FieldOfView = DesignFieldOfView;

	/** Multiplies mouse and right-stick look (1 = template default). */
	UPROPERTY(Config)
	float LookSensitivity = 1.0f;

	UPROPERTY(Config)
	bool bInvertLookY = false;

	UPROPERTY(Config)
	bool bSubtitles = true;

	UPROPERTY(Config)
	int32 SubtitleSize = 1;

	UPROPERTY(Config)
	float Brightness = 100.0f;

	UPROPERTY(Config)
	bool bMotionBlur = true;

	UPROPERTY(Config)
	bool bMacFullScreen = true;

	UPROPERTY(Config)
	EKochUpscaler Upscaler = EKochUpscaler::TSR;

	UPROPERTY(Config)
	float RenderScale = DefaultRenderScale;

	/** 0..1 linear gain. */
	UPROPERTY(Config)
	float MasterVolume = 1.0f;

	UPROPERTY(Config)
	float MusicVolume = 0.8f;

	UPROPERTY(Config)
	float EffectsVolume = 1.0f;

	UPROPERTY(Config)
	float VoiceVolume = 1.0f;

private:
	void ApplyAudio(UWorld* World);

	/** Runtime-only mix carrying the per-class volume overrides. */
	UPROPERTY(Transient)
	TObjectPtr<USoundMix> VolumeMix;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> UIHover;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> UIClick;

	/** The classes the mix overrides: nothing else keeps them loaded across a map change, and a collected class leaves a
	 *  dead override behind (the slider stops working and the audio device logs a warning every frame). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundClass>> MixedClasses;

	bool bUISoundsLoaded = false;
};
