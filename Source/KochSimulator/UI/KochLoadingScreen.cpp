// See KochLoadingScreen.h. Pattern: ShooterGame / Lyra CommonLoadingScreen (PreLoadMap -> IGameMoviePlayer::SetupLoadingScreen).

#include "UI/KochLoadingScreen.h"
#include "MoviePlayer.h"
#include "Styling/CoreStyle.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "KochLoadingScreen"

namespace
{
	constexpr float LoadingMinSeconds = 2.0f; // long enough to read a tip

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
		};
	}
}

void SKochLoadingScreen::Construct(const FArguments& InArgs)
{
	const FLinearColor Text(FColor(232, 228, 218));
	const FLinearColor TextDim(FColor(150, 146, 138));
	const FLinearColor Amber(FColor(255, 176, 0));

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SBorder).BorderImage(&BackBrush)
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(FMargin(72.0f, 0.0f, 0.0f, 72.0f))
		[
			SNew(SVerticalBox)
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
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(LOCTEXT("TipHeading", "TIP")).Font(LoadingFont("BoldCondensed", 15, 350)).ColorAndOpacity(Amber)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
			[
				SNew(STextBlock).Text(InArgs._Tip).Font(LoadingFont("Regular", 19)).ColorAndOpacity(TextDim).WrapTextAt(720.0f)
			]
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
				SNew(SThrobber).NumPieces(3)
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

void UKochLoadingScreenSubsystem::HandlePreLoadMap(const FString& MapName)
{
	IGameMoviePlayer* MoviePlayer = IsMoviePlayerEnabled() ? GetMoviePlayer() : nullptr;
	if (!MoviePlayer)
	{
		return;
	}
	const TArray<FText> Tips = LoadingTips();
	FLoadingScreenAttributes Attributes;
	Attributes.bAutoCompleteWhenLoadingCompletes = true;
	Attributes.bMoviesAreSkippable = false;
	Attributes.MinimumLoadingScreenDisplayTime = LoadingMinSeconds;
	Attributes.WidgetLoadingScreen = SNew(SKochLoadingScreen).Tip(Tips[NextTip++ % Tips.Num()]);
	MoviePlayer->SetupLoadingScreen(Attributes);
}

#undef LOCTEXT_NAMESPACE
