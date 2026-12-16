// See KochLoadingScreen.h. Pattern: ShooterGame / Lyra CommonLoadingScreen (PreLoadMap -> IGameMoviePlayer::SetupLoadingScreen).

#include "UI/KochLoadingScreen.h"
#include "UI/KochFrameCapture.h"
#if WITH_EDITOR
#include "TextureCompiler.h"
#endif
#include "Save/KochSaveSubsystem.h"
#include "UI/KochUISettings.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "MoviePlayer.h"
#include "Styling/CoreStyle.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "KochLoadingScreen"

namespace
{
	constexpr float LoadingMinSeconds = 2.0f; // long enough to read a tip

	// stills made by Scripts/Unreal/story/import_loading_images.py (never streamed, UI compression); missing ones are skipped
	const TCHAR* const LoadingKeyArt[] = {
		TEXT("/Game/KochSimulator/UI/Loading/T_Loading_KeyArt.T_Loading_KeyArt"),
		TEXT("/Game/KochSimulator/UI/Loading/T_Loading_Yard.T_Loading_Yard"),
		TEXT("/Game/KochSimulator/UI/Loading/T_Loading_BlockCHall.T_Loading_BlockCHall"),
	};

	FSlateFontInfo LoadingFont(const FName Typeface, int32 Size, int32 Spacing = 0)
	{
		FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(Typeface, Size);
		Font.LetterSpacing = Spacing;
		return Font;
	}

	// control tips (not story text): what a first-time player most often misses
	TArray<FText> LoadingTips()
	{
		return {
			LOCTEXT("TipCase", "Q takes the rifle out of the guitar case and packs it away again."),
			LOCTEXT("TipSlots", "1 to 4 or the mouse wheel switch between your rifle, sidearm, knife and pepper spray."),
			LOCTEXT("TipMove", "Hold right mouse to aim, Shift to sprint, C or Ctrl to crouch."),
			LOCTEXT("TipReload", "R reloads. B switches the fire mode."),
			LOCTEXT("TipUse", "E reads notes and emails and talks to KOCH staff."),
			LOCTEXT("TipAlert", "The KOCH ALERT meter shows what security knows. Stay out of sight to keep it calm."),
			LOCTEXT("TipPause", "Esc or P pauses. Field of view, sensitivity and subtitles are in Settings."),
			LOCTEXT("TipSave", "Checkpoints save the game. Continue and Chapters in the main menu pick up from them."),
		};
	}
}

double SKochLoadingScreen::CaptureClock = -1.0;

namespace
{
	constexpr double LoadingZoomSeconds = 12.0;   // the still drifts in over this long (Ken Burns)
	constexpr float LoadingZoomAmount = 0.07f;    // final extra scale
	constexpr float LoadingSweepWidth = 150.0f;   // px, the bar under LOADING
	constexpr float LoadingSweepBlock = 40.0f;    // px, the moving block
}

double SKochLoadingScreen::Elapsed() const
{
	return CaptureClock >= 0.0 ? CaptureClock : FPlatformTime::Seconds() - StartTime;
}

TOptional<FSlateRenderTransform> SKochLoadingScreen::GetPhotoTransform() const
{
	// eased slow push-in with a slight drift right: the still reads as a camera, not a wallpaper
	const float A = static_cast<float>(FMath::Clamp(Elapsed() / LoadingZoomSeconds, 0.0, 1.0));
	const float Ease = A * (2.0f - A);
	return FSlateRenderTransform(FScale2D(1.0f + LoadingZoomAmount * Ease), FVector2D(-18.0f * Ease, -6.0f * Ease));
}

FSlateColor SKochLoadingScreen::GetDotColor(int32 Index) const
{
	// three dots pulse one after another (0.9 s cycle)
	const double Phase = FMath::Fmod(Elapsed() * 1.1 - Index * 0.22, 1.0);
	const float Pulse = 0.25f + 0.75f * FMath::Max(0.0f, FMath::Sin(static_cast<float>(Phase) * PI));
	return FSlateColor(FLinearColor(1.0f, 1.0f, 1.0f, Pulse)); // tints AmberBrush
}

FMargin SKochLoadingScreen::GetSweepPadding() const
{
	const float A = static_cast<float>(FMath::Fmod(Elapsed() / 1.4, 1.0));
	const float Ease = 0.5f - 0.5f * FMath::Cos(A * PI);
	return FMargin((LoadingSweepWidth - LoadingSweepBlock) * Ease, 0.0f, 0.0f, 0.0f);
}

void SKochLoadingScreen::Construct(const FArguments& InArgs)
{
	StartTime = FPlatformTime::Seconds();
	const FLinearColor Text(FColor(232, 228, 218));
	const FLinearColor TextDim(FColor(150, 146, 138));
	const FLinearColor Amber(FColor(255, 176, 0));

	UTexture2D* Image = InArgs._Image;
	const EVisibility ImageVisibility = Image ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
	if (Image)
	{
		ImageBrush.SetResourceObject(Image);
		ImageBrush.ImageSize = FVector2D(Image->GetSizeX(), Image->GetSizeY());
		ImageBrush.DrawAs = ESlateBrushDrawType::Image;
	}

	TSharedRef<SVerticalBox> TextColumn = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock).Text(LOCTEXT("Brand", "KOCH")).Font(LoadingFont("Black", 64, 420)).ColorAndOpacity(Text)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(4.0f, 2.0f, 0.0f, 22.0f))
		[
			SNew(SBox).WidthOverride(80.0f).HeightOverride(3.0f)
			[
				SNew(SBorder).BorderImage(&AmberBrush)
			]
		];
	if (!InArgs._Caption.IsEmpty())
	{
		TextColumn->AddSlot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 18.0f))
		[
			SNew(STextBlock).Text(InArgs._Caption.ToUpper()).Font(LoadingFont("BoldCondensed", 30, 300)).ColorAndOpacity(Text)
		];
	}
	TextColumn->AddSlot().AutoHeight()
	[
		SNew(STextBlock).Text(LOCTEXT("TipHeading", "TIP")).Font(LoadingFont("BoldCondensed", 15, 350)).ColorAndOpacity(Amber)
	];
	TextColumn->AddSlot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
	[
		SNew(STextBlock).Text(InArgs._Tip).Font(LoadingFont("Regular", 19)).ColorAndOpacity(TextDim).WrapTextAt(720.0f)
	];

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SBorder).BorderImage(&BackBrush)
		]
		// the still fills the screen (cropped, never letterboxed); two dark layers keep the text readable over it
		+ SOverlay::Slot()
		[
			SNew(SScaleBox).Stretch(EStretch::ScaleToFill).Visibility(ImageVisibility)
			.RenderTransformPivot(FVector2D(0.5f, 0.5f))
			.RenderTransform_Lambda([this]() { return GetPhotoTransform(); })
			[
				SNew(SImage).Image(&ImageBrush)
			]
		]
		+ SOverlay::Slot()
		[
			SNew(SBorder).BorderImage(&DimBrush).Visibility(ImageVisibility)
		]
		+ SOverlay::Slot().VAlign(VAlign_Bottom)
		[
			SNew(SBox).HeightOverride(420.0f).Visibility(ImageVisibility)
			[
				SNew(SBorder).BorderImage(&BandBrush)
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(FMargin(72.0f, 0.0f, 0.0f, 72.0f))
		[
			TextColumn
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(0.0f, 0.0f, 72.0f, 76.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 14.0f, 0.0f))
			[
				SNew(STextBlock).Text(LOCTEXT("Loading", "LOADING")).Font(LoadingFont("BoldCondensed", 20, 600)).ColorAndOpacity(Amber)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(SBox).WidthOverride(7.0f).HeightOverride(7.0f)
					[
						SNew(SBorder).BorderImage(&AmberBrush).BorderBackgroundColor_Lambda([this]() { return GetDotColor(0); })
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(SBox).WidthOverride(7.0f).HeightOverride(7.0f)
					[
						SNew(SBorder).BorderImage(&AmberBrush).BorderBackgroundColor_Lambda([this]() { return GetDotColor(1); })
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(7.0f).HeightOverride(7.0f)
					[
						SNew(SBorder).BorderImage(&AmberBrush).BorderBackgroundColor_Lambda([this]() { return GetDotColor(2); })
					]
				]
			]
		]
	];
}

void UKochLoadingScreenSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// PIE loads maps without blocking and has no movie player loading screen
	if (!GIsEditor && !IsRunningDedicatedServer())
	{
		PreLoadMapHandle = FCoreUObjectDelegates::PreLoadMap.AddUObject(this, &UKochLoadingScreenSubsystem::HandlePreLoadMap);
	}
}

void UKochLoadingScreenSubsystem::Deinitialize()
{
	FCoreUObjectDelegates::PreLoadMap.Remove(PreLoadMapHandle);
	Super::Deinitialize();
}

UTexture2D* UKochLoadingScreenSubsystem::PickKeyArt()
{
	constexpr int32 Count = UE_ARRAY_COUNT(LoadingKeyArt);
	for (int32 Try = 0; Try < Count; ++Try)
	{
		const TCHAR* Path = LoadingKeyArt[NextImage++ % Count];
		// blocking is fine here: the map load that follows blocks anyway
		if (UTexture2D* Texture = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(Path)).LoadSynchronous())
		{
			return Texture;
		}
	}
	return nullptr;
}

void UKochLoadingScreenSubsystem::HandlePreLoadMap(const FString& MapName)
{
	IGameMoviePlayer* MoviePlayer = IsMoviePlayerEnabled() ? GetMoviePlayer() : nullptr;
	if (!MoviePlayer)
	{
		return;
	}

	// Continue / a chapter: that place's own screenshot; otherwise a key-art still, named only when entering the prologue
	FText Caption;
	ShownImage = nullptr;
	if (const UKochSaveSubsystem* Saves = GetGameInstance()->GetSubsystem<UKochSaveSubsystem>(); Saves && Saves->IsRestoring())
	{
		ShownImage = Saves->GetPendingLoadImage();
		Caption = Saves->GetPendingLoadCaption();
	}
	if (!ShownImage)
	{
		ShownImage = PickKeyArt();
	}
	if (Caption.IsEmpty() && MapName == GetDefault<UKochUISettings>()->PrologueMap.GetLongPackageName())
	{
		Caption = LOCTEXT("Prologue", "Prologue");
	}

	const TArray<FText> Tips = LoadingTips();
	FLoadingScreenAttributes Attributes;
	Attributes.bAutoCompleteWhenLoadingCompletes = true;
	Attributes.bMoviesAreSkippable = false;
	Attributes.MinimumLoadingScreenDisplayTime = LoadingMinSeconds;
	const FText Tip = Tips[NextTip++ % Tips.Num()];
	if (ShownImage)
	{
#if WITH_EDITOR
		// uncooked runs (-game from the editor binary) compile textures in the background and draw a grey stand-in
		FTextureCompilingManager::Get().FinishCompilation({ ShownImage.Get() });
#endif
		ShownImage->SetForceMipLevelsToBeResident(30.0f); // a sharp still, not the first streamed mip
		ShownImage->WaitForStreaming();
	}
	Attributes.WidgetLoadingScreen = SNew(SKochLoadingScreen).Tip(Tip).Caption(Caption).Image(ShownImage.Get());
	MoviePlayer->SetupLoadingScreen(Attributes);
	// video capture (-capturevideo): the same screen into the frame sequence, which the movie player never reaches
	if (UKochFrameCaptureSubsystem* Capture = GetGameInstance()->GetSubsystem<UKochFrameCaptureSubsystem>())
	{
		Capture->CaptureWidget(SNew(SKochLoadingScreen).Tip(Tip).Caption(Caption).Image(ShownImage.Get()), LoadingMinSeconds + 2.0f);
	}
}

#undef LOCTEXT_NAMESPACE
