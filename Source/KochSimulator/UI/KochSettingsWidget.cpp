// See KochSettingsWidget.h.

#include "UI/KochSettingsWidget.h"
#include "UI/KochGameUserSettings.h"
#include "UI/KochMenuButton.h"
#include "UI/KochSettingRow.h"
#include "UI/KochUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#include "InputCoreTypes.h"
#include "Kismet/KismetSystemLibrary.h"

#define LOCTEXT_NAMESPACE "KochSettings"

namespace
{
	constexpr float SettingsFrameCaps[] = { 0.0f, 30.0f, 60.0f, 90.0f, 120.0f, 144.0f, 165.0f, 240.0f };
	constexpr float SettingsRenderScales[] = { 0.0f, 100.0f, 83.0f, 75.0f, 67.0f, 58.0f, 50.0f };   // 0 = upscaler default
	constexpr float SettingsConfirmSeconds = 12.0f; // s before an unconfirmed display change reverts

	UGameUserSettings* SettingsEngine()
	{
		return GEngine ? GEngine->GetGameUserSettings() : nullptr;
	}

	template <int32 N>
	int32 SettingsNearestIndex(const float (&Values)[N], float Value)
	{
		int32 Best = 0;
		for (int32 Index = 1; Index < N; ++Index)
		{
			if (FMath::Abs(Values[Index] - Value) < FMath::Abs(Values[Best] - Value))
			{
				Best = Index;
			}
		}
		return Best;
	}

	// -1 = custom levels, 4 = cinematic: both shown as Epic
	int32 SettingsQualityIndex(const UGameUserSettings* Settings)
	{
		const int32 Level = Settings ? Settings->GetOverallScalabilityLevel() : 3;
		return Level < 0 ? 3 : FMath::Min(Level, 3);
	}

	int32 SettingsWindowIndex(const UGameUserSettings* Settings)
	{
#if PLATFORM_MAC
		return UKochGameUserSettings::Get()->GetMacFullScreen() ? int32(EWindowMode::WindowedFullscreen) : int32(EWindowMode::Windowed);
#else
		return Settings ? int32(Settings->GetFullscreenMode()) : int32(EWindowMode::WindowedFullscreen);
#endif
	}

	FText SettingsPercent(float Value)
	{
		return FText::Format(LOCTEXT("PercentFmt", "{0}%"), FText::AsNumber(FMath::RoundToInt(Value)));
	}

	TArray<FText> SettingsOffOn()
	{
		return { LOCTEXT("Off", "Off"), LOCTEXT("On", "On") };
	}
}


void UKochSettingsWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);

	UKochGameUserSettings* Koch = UKochGameUserSettings::Get();
	UGameUserSettings* Engine = SettingsEngine();

	// full-screen scrim, centred panel
	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;
	UBorder* Scrim = WidgetTree->ConstructWidget<UBorder>();
	Scrim->SetBrush(KochUI::Brush(KochUI::Charcoal.CopyWithNewOpacity(0.82f)));
	UCanvasPanelSlot* ScrimSlot = Canvas->AddChildToCanvas(Scrim);
	ScrimSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
	ScrimSlot->SetOffsets(FMargin(0.0f));

	UVerticalBox* Panel = WidgetTree->ConstructWidget<UVerticalBox>();
	USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>();
	PanelSize->SetWidthOverride(820.0f);
	PanelSize->SetContent(Panel);
	UCanvasPanelSlot* PanelSlot = Canvas->AddChildToCanvas(PanelSize);
	PanelSlot->SetAnchors(FAnchors(0.5f, 0.06f, 0.5f, 0.94f));
	PanelSlot->SetAlignment(FVector2D(0.5, 0.0));
	PanelSlot->SetOffsets(FMargin(0.0f, 0.0f, 820.0f, 0.0f));

	UTextBlock* Title = KochUI::MakeText(WidgetTree, LOCTEXT("Title", "SETTINGS"), KochUI::Font("BoldCondensed", 40, 200), KochUI::Text);
	Panel->AddChildToVerticalBox(Title)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));
	UBorder* Rule = WidgetTree->ConstructWidget<UBorder>();
	Rule->SetBrush(KochUI::Brush(KochUI::Amber));
	USizeBox* RuleSize = WidgetTree->ConstructWidget<USizeBox>();
	RuleSize->SetHeightOverride(2.0f);
	RuleSize->SetWidthOverride(72.0f);
	RuleSize->SetContent(Rule);
	Panel->AddChildToVerticalBox(RuleSize)->SetHorizontalAlignment(HAlign_Left);

	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	UVerticalBoxSlot* ScrollSlot = Panel->AddChildToVerticalBox(Scroll);
	ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ScrollSlot->SetPadding(FMargin(0.0f, 16.0f));
	List = WidgetTree->ConstructWidget<UVerticalBox>();
	Scroll->AddChild(List);

	// --- display
	AddSection(LOCTEXT("Display", "DISPLAY"));
	QualityRow = AddRow();
	QualityRow->InitChoice(LOCTEXT("Quality", "Graphics quality"),
		{ LOCTEXT("Low", "Low"), LOCTEXT("Medium", "Medium"), LOCTEXT("High", "High"), LOCTEXT("Epic", "Epic") },
		SettingsQualityIndex(Engine),
		[this](int32 Index)
		{
			if (UGameUserSettings* Settings = SettingsEngine())
			{
				Settings->SetOverallScalabilityLevel(Index);
				ApplyKoch(); // re-applies the render scale the preset just reset, and the rest of the settings
			}
		});

	WindowRow = AddRow();
	WindowRow->InitChoice(LOCTEXT("WindowMode", "Window mode"),
		{ LOCTEXT("Fullscreen", "Fullscreen"), LOCTEXT("Borderless", "Borderless window"), LOCTEXT("Windowed", "Windowed") },
		SettingsWindowIndex(Engine),
		[this](int32 Index)
		{
#if PLATFORM_MAC
			// both full-screen choices are the same macOS full screen; never through the engine's blocking switch
			UKochGameUserSettings::Get()->SetMacFullScreen(Index != int32(EWindowMode::Windowed));
			ApplyKoch();
#else
			if (UGameUserSettings* Settings = SettingsEngine())
			{
				Settings->SetFullscreenMode(EWindowMode::ConvertIntToWindowMode(Index));
				RefreshResolutions();
				ApplyResolution();
			}
#endif
		});

	ResolutionRow = AddRow();
	ResolutionRow->InitChoice(LOCTEXT("Resolution", "Resolution"), {}, 0,
		[this](int32 Index)
		{
			UGameUserSettings* Settings = SettingsEngine();
			if (Settings && Resolutions.IsValidIndex(Index))
			{
				Settings->SetScreenResolution(Resolutions[Index]);
				ApplyResolution();
			}
		});
	RefreshResolutions();

	VSyncRow = AddRow();
	VSyncRow->InitChoice(LOCTEXT("VSync", "VSync"), SettingsOffOn(), Engine && Engine->IsVSyncEnabled() ? 1 : 0,
		[this](int32 Index)
		{
			if (UGameUserSettings* Settings = SettingsEngine())
			{
				Settings->SetVSyncEnabled(Index == 1);
				Settings->ApplyNonResolutionSettings();
			}
		});

	TArray<FText> CapNames;
	for (const float Cap : SettingsFrameCaps)
	{
		CapNames.Add(Cap <= 0.0f ? LOCTEXT("Unlimited", "Unlimited") : FText::Format(LOCTEXT("FpsFmt", "{0} FPS"), FText::AsNumber(int32(Cap))));
	}
	FrameCapRow = AddRow();
	FrameCapRow->InitChoice(LOCTEXT("FrameCap", "Frame rate limit"), MoveTemp(CapNames), Engine ? SettingsNearestIndex(SettingsFrameCaps, Engine->GetFrameRateLimit()) : 0,
		[this](int32 Index)
		{
			if (UGameUserSettings* Settings = SettingsEngine())
			{
				Settings->SetFrameRateLimit(SettingsFrameCaps[Index]);
				Settings->ApplyNonResolutionSettings();
			}
		});

	// DLSS / FSR need their vendor plugins, which this engine install does not have; TSR is the baseline (AGENTS.md)
	UpscalerRow = AddRow();
	UpscalerRow->InitChoice(LOCTEXT("Upscaler", "Upscaler / anti-aliasing"),
		{ LOCTEXT("TSR", "TSR (Unreal)"), LOCTEXT("TAA", "TAA (faster)") }, int32(Koch->GetUpscaler()),
		[this](int32 Index)
		{
			UKochGameUserSettings::Get()->SetUpscaler(Index == 1 ? EKochUpscaler::TAA : EKochUpscaler::TSR);
			ApplyKoch();
		});

	TArray<FText> ScaleNames;
	for (const float Scale : SettingsRenderScales)
	{
		ScaleNames.Add(Scale <= 0.0f ? LOCTEXT("Auto", "Auto") : SettingsPercent(Scale));
	}
	RenderScaleRow = AddRow();
	RenderScaleRow->InitChoice(LOCTEXT("RenderScale", "Render resolution"), MoveTemp(ScaleNames), SettingsNearestIndex(SettingsRenderScales, Koch->GetRenderScale()),
		[this](int32 Index)
		{
			UKochGameUserSettings::Get()->SetRenderScale(SettingsRenderScales[Index]);
			ApplyKoch();
		});

	MotionBlurRow = AddRow();
	MotionBlurRow->InitChoice(LOCTEXT("MotionBlur", "Motion blur"), SettingsOffOn(), Koch->GetMotionBlur() ? 1 : 0,
		[this](int32 Index)
		{
			UKochGameUserSettings::Get()->SetMotionBlur(Index == 1);
			ApplyKoch();
		});

	BrightnessRow = AddRow();
	BrightnessRow->InitSlider(LOCTEXT("Brightness", "Brightness"), 70.0f, 130.0f, 1.0f, Koch->GetBrightness(), &SettingsPercent,
		[this](float Value)
		{
			UKochGameUserSettings::Get()->SetBrightness(Value);
			ApplyKoch();
		});

	// --- controls
	AddSection(LOCTEXT("Controls", "CONTROLS"));
	FovRow = AddRow();
	FovRow->InitSlider(LOCTEXT("Fov", "Field of view"), UKochGameUserSettings::MinFieldOfView, UKochGameUserSettings::MaxFieldOfView, 1.0f, Koch->GetFieldOfView(),
		[](float Value) { return FText::Format(LOCTEXT("DegFmt", "{0}°"), FText::AsNumber(FMath::RoundToInt(Value))); },
		[](float Value) { UKochGameUserSettings::Get()->SetFieldOfView(Value); });

	SensitivityRow = AddRow();
	SensitivityRow->InitSlider(LOCTEXT("Sensitivity", "Look sensitivity"), 0.2f, 3.0f, 0.05f, Koch->GetLookSensitivity(),
		[](float Value)
		{
			FNumberFormattingOptions Options;
			Options.MinimumFractionalDigits = 2;
			Options.MaximumFractionalDigits = 2;
			return FText::AsNumber(Value, &Options);
		},
		[](float Value) { UKochGameUserSettings::Get()->SetLookSensitivity(Value); });

	InvertRow = AddRow();
	InvertRow->InitChoice(LOCTEXT("InvertY", "Invert vertical look"), SettingsOffOn(), Koch->GetInvertLookY() ? 1 : 0,
		[](int32 Index) { UKochGameUserSettings::Get()->SetInvertLookY(Index == 1); });

	// --- audio
	AddSection(LOCTEXT("Audio", "AUDIO"));
	const TPair<EKochVolume, FText> Channels[] =
	{
		{ EKochVolume::Master, LOCTEXT("Master", "Master volume") },
		{ EKochVolume::Music, LOCTEXT("Music", "Music") },
		{ EKochVolume::Effects, LOCTEXT("Effects", "Effects") },
		{ EKochVolume::Voice, LOCTEXT("Voice", "Dialogue") },
	};
	for (const TPair<EKochVolume, FText>& Channel : Channels)
	{
		UKochSettingRow* Row = AddRow();
		const EKochVolume Volume = Channel.Key;
		Row->InitSlider(Channel.Value, 0.0f, 100.0f, 1.0f, Koch->GetVolume(Volume) * 100.0f, &SettingsPercent,
			[this, Volume](float Value)
			{
				UKochGameUserSettings::Get()->SetVolume(Volume, Value / 100.0f);
				ApplyKoch();
			});
		VolumeRows.Add(Row);
	}

	// --- interface
	AddSection(LOCTEXT("Interface", "INTERFACE"));
	SubtitlesRow = AddRow();
	SubtitlesRow->InitChoice(LOCTEXT("Subtitles", "Subtitles"), SettingsOffOn(), Koch->GetSubtitlesEnabled() ? 1 : 0,
		[](int32 Index)
		{
			UKochGameUserSettings::Get()->SetSubtitlesEnabled(Index == 1);
			UKochGameUserSettings::OnApplied.Broadcast();
		});

	SubtitleSizeRow = AddRow();
	SubtitleSizeRow->InitChoice(LOCTEXT("SubtitleSize", "Subtitle size"),
		{ LOCTEXT("Small", "Small"), LOCTEXT("MediumSize", "Medium"), LOCTEXT("Large", "Large") }, Koch->GetSubtitleSize(),
		[](int32 Index)
		{
			UKochGameUserSettings::Get()->SetSubtitleSize(Index);
			UKochGameUserSettings::OnApplied.Broadcast();
		});

	// --- display confirmation (after a resolution or window change), above the footer
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		ConfirmText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("Medium", 17), KochUI::Text, false);
		Row->AddChildToHorizontalBox(ConfirmText)->SetVerticalAlignment(VAlign_Center);
		UHorizontalBoxSlot* Spacer = Row->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USizeBox>());
		Spacer->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UKochMenuButton* Keep = WidgetTree->ConstructWidget<UKochMenuButton>(UKochMenuButton::StaticClass());
		Keep->Setup(LOCTEXT("Keep", "KEEP"), 20);
		Keep->OnClickedNative.AddUObject(this, &UKochSettingsWidget::KeepDisplay);
		Row->AddChildToHorizontalBox(Keep)->SetVerticalAlignment(VAlign_Center);
		UKochMenuButton* Revert = WidgetTree->ConstructWidget<UKochMenuButton>(UKochMenuButton::StaticClass());
		Revert->Setup(LOCTEXT("Revert", "REVERT"), 20);
		Revert->OnClickedNative.AddUObject(this, &UKochSettingsWidget::RevertDisplay);
		Row->AddChildToHorizontalBox(Revert)->SetVerticalAlignment(VAlign_Center);
		UBorder* Plate = WidgetTree->ConstructWidget<UBorder>();
		Plate->SetBrush(KochUI::Brush(KochUI::Amber.CopyWithNewOpacity(0.14f), 3.0f));
		Plate->SetPadding(FMargin(16.0f, 6.0f));
		Plate->SetContent(Row);
		ConfirmBar = Plate;
		ConfirmBar->SetVisibility(ESlateVisibility::Collapsed);
		Panel->AddChildToVerticalBox(Plate)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));
	}

	// --- footer
	UHorizontalBox* Footer = WidgetTree->ConstructWidget<UHorizontalBox>();
	Panel->AddChildToVerticalBox(Footer);
	UKochMenuButton* Back = WidgetTree->ConstructWidget<UKochMenuButton>(UKochMenuButton::StaticClass());
	Back->Setup(LOCTEXT("Back", "BACK"), 24);
	Back->OnClickedNative.AddUObject(this, &UKochSettingsWidget::Close);
	Footer->AddChildToHorizontalBox(Back);
	UHorizontalBoxSlot* Gap = Footer->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USizeBox>());
	Gap->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UKochMenuButton* Reset = WidgetTree->ConstructWidget<UKochMenuButton>(UKochMenuButton::StaticClass());
	Reset->Setup(LOCTEXT("Reset", "RESET TO DEFAULTS"), 18);
	Reset->OnClickedNative.AddUObject(this, &UKochSettingsWidget::ResetToDefaults);
	Footer->AddChildToHorizontalBox(Reset)->SetVerticalAlignment(VAlign_Center);
}

void UKochSettingsWidget::AddSection(const FText& Title)
{
	UTextBlock* Header = KochUI::MakeText(WidgetTree, Title, KochUI::Font("BoldCondensed", 18, 250), KochUI::Amber, false);
	List->AddChildToVerticalBox(Header)->SetPadding(FMargin(0.0f, List->GetChildrenCount() > 0 ? 22.0f : 4.0f, 0.0f, 8.0f));
}

UKochSettingRow* UKochSettingsWidget::AddRow()
{
	UKochSettingRow* Row = WidgetTree->ConstructWidget<UKochSettingRow>(UKochSettingRow::StaticClass());
	List->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));
	return Row;
}

void UKochSettingsWidget::RefreshResolutions()
{
	UGameUserSettings* Settings = SettingsEngine();
	if (!Settings || !ResolutionRow)
	{
		return;
	}

	Resolutions.Reset();
	TArray<FIntPoint> Supported;
	if (!UKismetSystemLibrary::GetSupportedFullscreenResolutions(Supported))
	{
		UKismetSystemLibrary::GetConvenientWindowedResolutions(Supported);
	}
	for (const FIntPoint& Size : Supported)
	{
		if (Size.Y >= 720)
		{
			Resolutions.AddUnique(Size);
		}
	}
	const FIntPoint Current = Settings->GetFullscreenMode() == EWindowMode::WindowedFullscreen ? Settings->GetDesktopResolution() : Settings->GetScreenResolution();
	Resolutions.AddUnique(Current);
	Resolutions.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X * A.Y < B.X * B.Y; });

	TArray<FText> Names;
	for (const FIntPoint& Size : Resolutions)
	{
		Names.Add(FText::Format(LOCTEXT("ResFmt", "{0} x {1}"), FText::AsNumber(Size.X, &FNumberFormattingOptions::DefaultNoGrouping()), FText::AsNumber(Size.Y, &FNumberFormattingOptions::DefaultNoGrouping())));
	}
	ResolutionRow->SetOptions(MoveTemp(Names), Resolutions.IndexOfByKey(Current));
	// borderless always runs at the desktop resolution
	ResolutionRow->SetIsEnabled(Settings->GetFullscreenMode() != EWindowMode::WindowedFullscreen);
}

void UKochSettingsWidget::ApplyResolution()
{
#if PLATFORM_MAC
	if (UKochGameUserSettings::Get()->GetMacFullScreen())
	{
		return; // full screen is always the desktop size
	}
#endif
	if (UGameUserSettings* Settings = SettingsEngine())
	{
		Settings->ApplyResolutionSettings(false);
		// a mode the monitor cannot show would leave the player blind: it reverts unless kept
		ConfirmLeft = SettingsConfirmSeconds;
		ConfirmBar->SetVisibility(ESlateVisibility::Visible);
	}
}

void UKochSettingsWidget::KeepDisplay()
{
	ConfirmLeft = -1.0f;
	ConfirmBar->SetVisibility(ESlateVisibility::Collapsed);
	if (UGameUserSettings* Settings = SettingsEngine())
	{
		Settings->ConfirmVideoMode();
		UKochGameUserSettings::SaveAll();
	}
}

void UKochSettingsWidget::RevertDisplay()
{
	ConfirmLeft = -1.0f;
	ConfirmBar->SetVisibility(ESlateVisibility::Collapsed);
	if (UGameUserSettings* Settings = SettingsEngine())
	{
		Settings->RevertVideoMode();
		Settings->ApplyResolutionSettings(false);
		WindowRow->SetIndex(int32(Settings->GetFullscreenMode()));
		RefreshResolutions();
	}
}

void UKochSettingsWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (ConfirmLeft < 0.0f)
	{
		return;
	}
	// Slate time: counts down while the game is paused
	ConfirmLeft -= InDeltaTime;
	if (ConfirmLeft <= 0.0f)
	{
		RevertDisplay();
		return;
	}
	ConfirmText->SetText(FText::Format(LOCTEXT("ConfirmFmt", "Keep these display settings? Reverting in {0} s"), FText::AsNumber(FMath::CeilToInt(ConfirmLeft))));
}

void UKochSettingsWidget::ApplyKoch()
{
	UKochGameUserSettings::Get()->ApplyKochSettings(this);
}

void UKochSettingsWidget::ResetToDefaults()
{
	UKochGameUserSettings* Koch = UKochGameUserSettings::Get();
	UGameUserSettings* Engine = SettingsEngine();
	if (Engine && Engine != Koch)
	{
		Engine->SetToDefaults();
	}
	Koch->SetToDefaults();
	if (Engine)
	{
		// keep the window as it is: a reset should not throw a player out of fullscreen mid-menu
		Engine->SetFullscreenMode(Engine->GetLastConfirmedFullscreenMode());
		Engine->SetScreenResolution(Engine->GetLastConfirmedScreenResolution());
		Engine->SetOverallScalabilityLevel(UKochGameUserSettings::DefaultQualityLevel);
		Engine->ApplyNonResolutionSettings();
	}
	ApplyKoch();
	RefreshAll();
}

void UKochSettingsWidget::RefreshAll()
{
	const UKochGameUserSettings* Koch = UKochGameUserSettings::Get();
	if (const UGameUserSettings* Engine = SettingsEngine())
	{
		QualityRow->SetIndex(SettingsQualityIndex(Engine));
		WindowRow->SetIndex(SettingsWindowIndex(Engine));
		VSyncRow->SetIndex(Engine->IsVSyncEnabled() ? 1 : 0);
		FrameCapRow->SetIndex(SettingsNearestIndex(SettingsFrameCaps, Engine->GetFrameRateLimit()));
	}
	RefreshResolutions();
	UpscalerRow->SetIndex(int32(Koch->GetUpscaler()));
	RenderScaleRow->SetIndex(SettingsNearestIndex(SettingsRenderScales, Koch->GetRenderScale()));
	FovRow->SetSliderValue(Koch->GetFieldOfView());
	SensitivityRow->SetSliderValue(Koch->GetLookSensitivity());
	InvertRow->SetIndex(Koch->GetInvertLookY() ? 1 : 0);
	const EKochVolume Volumes[] = { EKochVolume::Master, EKochVolume::Music, EKochVolume::Effects, EKochVolume::Voice };
	for (int32 Index = 0; Index < VolumeRows.Num(); ++Index)
	{
		VolumeRows[Index]->SetSliderValue(Koch->GetVolume(Volumes[Index]) * 100.0f);
	}
	SubtitlesRow->SetIndex(Koch->GetSubtitlesEnabled() ? 1 : 0);
	SubtitleSizeRow->SetIndex(Koch->GetSubtitleSize());
	BrightnessRow->SetSliderValue(Koch->GetBrightness());
	MotionBlurRow->SetIndex(Koch->GetMotionBlur() ? 1 : 0);
}

void UKochSettingsWidget::Close()
{
	if (bClosed)
	{
		return;
	}
	bClosed = true;
	if (ConfirmLeft >= 0.0f)
	{
		RevertDisplay(); // left without keeping the new display mode
	}
	UKochGameUserSettings::SaveAll();
	OnClosed.Broadcast();
}

void UKochSettingsWidget::NativeDestruct()
{
	// closed some other way (level change, owner removed it): still save
	if (!bClosed)
	{
		UKochGameUserSettings::SaveAll();
	}
	Super::NativeDestruct();
}

FReply UKochSettingsWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape || InKeyEvent.GetKey() == EKeys::Gamepad_FaceButton_Right)
	{
		Close();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

#undef LOCTEXT_NAMESPACE

void UKochSettingsWidget::FocusFirst()
{
	if (QualityRow)
	{
		QualityRow->FocusValue();
	}
}
