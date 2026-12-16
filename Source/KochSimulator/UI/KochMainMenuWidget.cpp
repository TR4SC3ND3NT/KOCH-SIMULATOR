// See KochMainMenuWidget.h.

#include "UI/KochMainMenuWidget.h"
#include "Misc/CommandLine.h"
#include "Save/KochSaveSubsystem.h"
#include "UI/KochChaptersWidget.h"
#include "UI/KochMenuButton.h"
#include "UI/KochCreditsWidget.h"
#include "Components/Button.h"
#include "UI/KochSettingsWidget.h"
#include "UI/KochUISettings.h"
#include "UI/KochUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "KochMainMenu"

namespace
{
	/** Backdrop drift: a slow Ken Burns pan so the still reads as a camera, not a wallpaper. */
	constexpr float MenuDriftPeriod = 40.0f;   // s for one sway
	constexpr float MenuDriftPixels = 28.0f;   // slate units
	constexpr float MenuBackdropScale = 1.08f; // overscan that hides the drift edges

	UBorder* MainMenuAddFill(UWidgetTree* Tree, UCanvasPanel* Canvas, const FLinearColor& Color, const FAnchors& Anchors)
	{
		UBorder* Fill = Tree->ConstructWidget<UBorder>();
		Fill->SetBrush(KochUI::Brush(Color));
		UCanvasPanelSlot* FillSlot = Canvas->AddChildToCanvas(Fill);
		FillSlot->SetAnchors(Anchors);
		FillSlot->SetOffsets(FMargin(0.0f));
		return Fill;
	}
}

void UKochMainMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);

	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;
	MainMenuAddFill(WidgetTree, Canvas, KochUI::Charcoal, FAnchors(0.0f, 0.0f, 1.0f, 1.0f));

	// campus still, if the backdrop has been captured (Scripts/Unreal/story/import_menu_backdrop.py)
	if (UTexture2D* Texture = GetDefault<UKochUISettings>()->MenuBackdrop.LoadSynchronous())
	{
		Backdrop = WidgetTree->ConstructWidget<UImage>();
		Backdrop->SetBrushFromTexture(Texture, false);
		Backdrop->SetRenderTransformPivot(FVector2D(0.5, 0.5));
		Backdrop->SetRenderScale(FVector2D(MenuBackdropScale, MenuBackdropScale));
		UCanvasPanelSlot* ImageSlot = Canvas->AddChildToCanvas(Backdrop);
		ImageSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
		ImageSlot->SetOffsets(FMargin(0.0f));
	}
	else
	{
		// no still yet: a huge faint wordmark as texture
		UTextBlock* Watermark = KochUI::MakeText(WidgetTree, LOCTEXT("Watermark", "KOCH"), KochUI::Font("Black", 420, 300), FLinearColor(1.0f, 1.0f, 1.0f, 0.025f), false);
		UCanvasPanelSlot* MarkSlot = Canvas->AddChildToCanvas(Watermark);
		MarkSlot->SetAnchors(FAnchors(1.0f, 1.0f));
		MarkSlot->SetAlignment(FVector2D(1.0, 1.0));
		MarkSlot->SetPosition(FVector2D(40.0, 120.0));
		MarkSlot->SetAutoSize(true);
	}

	// stepped left-to-right darkening so the text reads over any still
	MainMenuAddFill(WidgetTree, Canvas, FLinearColor(0.0f, 0.0f, 0.0f, 0.35f), FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
	MainMenuAddFill(WidgetTree, Canvas, FLinearColor(0.0f, 0.0f, 0.0f, 0.35f), FAnchors(0.0f, 0.0f, 0.5f, 1.0f));
	MainMenuAddFill(WidgetTree, Canvas, FLinearColor(0.0f, 0.0f, 0.0f, 0.25f), FAnchors(0.0f, 0.0f, 0.34f, 1.0f));

	// wordmark block
	UVerticalBox* Brand = WidgetTree->ConstructWidget<UVerticalBox>();
	UCanvasPanelSlot* BrandSlot = Canvas->AddChildToCanvas(Brand);
	BrandSlot->SetAnchors(FAnchors(0.08f, 0.22f));
	BrandSlot->SetAutoSize(true);
	Brand->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, LOCTEXT("Wordmark", "KOCH"), KochUI::Font("Black", 112, 420), KochUI::Text));
	UBorder* Rule = WidgetTree->ConstructWidget<UBorder>();
	Rule->SetBrush(KochUI::Brush(KochUI::Amber));
	USizeBox* RuleSize = WidgetTree->ConstructWidget<USizeBox>();
	RuleSize->SetWidthOverride(96.0f);
	RuleSize->SetHeightOverride(4.0f);
	RuleSize->SetContent(Rule);
	Brand->AddChildToVerticalBox(RuleSize)->SetPadding(FMargin(6.0f, 0.0f, 0.0f, 14.0f));
	Brand->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, LOCTEXT("Chapter", "PROLOGUE"), KochUI::Font("BoldCondensed", 22, 600), KochUI::Amber))
		->SetPadding(FMargin(6.0f, 0.0f, 0.0f, 0.0f));

	// buttons
	Buttons = WidgetTree->ConstructWidget<UVerticalBox>();
	UCanvasPanelSlot* ButtonsSlot = Canvas->AddChildToCanvas(Buttons);
	ButtonsSlot->SetAnchors(FAnchors(0.08f, 0.56f));
	ButtonsSlot->SetAutoSize(true);
	const UKochSaveSubsystem* Saves = UKochSaveSubsystem::Get(this);
	const bool bHasSave = Saves && Saves->HasSave();
	TArray<TPair<FText, void (UKochMainMenuWidget::*)()>, TInlineAllocator<6>> Entries;
	if (bHasSave)
	{
		Entries.Emplace(LOCTEXT("Continue", "CONTINUE"), &UKochMainMenuWidget::HandleContinue);
	}
	Entries.Emplace(bHasSave ? LOCTEXT("NewGame", "NEW GAME") : LOCTEXT("Play", "PLAY"), &UKochMainMenuWidget::HandlePlay);
	if (Saves && !Saves->GetChapters().IsEmpty())
	{
		Entries.Emplace(LOCTEXT("Chapters", "CHAPTERS"), &UKochMainMenuWidget::HandleChapters);
	}
	Entries.Emplace(LOCTEXT("Settings", "SETTINGS"), &UKochMainMenuWidget::HandleSettings);
	Entries.Emplace(LOCTEXT("Credits", "CREDITS"), &UKochMainMenuWidget::HandleCredits);
	Entries.Emplace(LOCTEXT("Quit", "QUIT"), &UKochMainMenuWidget::HandleQuit);
	for (const TPair<FText, void (UKochMainMenuWidget::*)()>& Entry : Entries)
	{
		UKochMenuButton* Button = WidgetTree->ConstructWidget<UKochMenuButton>(UKochMenuButton::StaticClass());
		Button->Setup(Entry.Key, 34);
		Button->OnClickedNative.AddUObject(this, Entry.Value);
		Buttons->AddChildToVerticalBox(Button)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
		if (!FirstButton)
		{
			FirstButton = Button;
		}
	}

	if (bHasSave)
	{
		BuildContinueCard(Canvas);
	}

	// loading plate (Play): stays on the last frame while the campus map loads
	LoadingPlate = MainMenuAddFill(WidgetTree, Canvas, KochUI::Charcoal, FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
	LoadingPlate->SetHorizontalAlignment(HAlign_Right);
	LoadingPlate->SetVerticalAlignment(VAlign_Bottom);
	LoadingPlate->SetPadding(FMargin(64.0f, 56.0f));
	LoadingPlate->SetContent(KochUI::MakeText(WidgetTree, LOCTEXT("Loading", "LOADING"), KochUI::Font("BoldCondensed", 22, 600), KochUI::Amber, false));
	LoadingPlate->SetVisibility(ESlateVisibility::Collapsed);
}

void UKochMainMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	DriftTime = 0.0f;
}

void UKochMainMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	// menu-only widget and a single transform update: cheaper and smoother than a timer
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (Backdrop)
	{
		DriftTime += InDeltaTime;
		const float Phase = DriftTime * UE_TWO_PI / MenuDriftPeriod;
		Backdrop->SetRenderTranslation(FVector2D(FMath::Sin(Phase) * MenuDriftPixels, FMath::Sin(Phase * 0.5f) * MenuDriftPixels * 0.4f));
	}
#if !UE_BUILD_SHIPPING
	TickShowcase(InDeltaTime);
#endif
}

#if !UE_BUILD_SHIPPING
namespace
{
	bool GKochShowcaseDone = false; // the menu is shown again after the credits: then the showcase quits
}

void UKochMainMenuWidget::TickShowcase(float DeltaSeconds)
{
	// "-showcase" (video recording, Scripts/Unreal/story/record_run.ps1): the menu, Settings, then Play with autoplay;
	// back on the menu after the end credits it quits. Development builds only.
	static const bool bShowcase = FParse::Param(FCommandLine::Get(), TEXT("showcase"));
	if (!bShowcase)
	{
		return;
	}
	const float Before = ShowcaseTime;
	ShowcaseTime += DeltaSeconds;
	auto Crossed = [Before, this](float At) { return Before < At && ShowcaseTime >= At; };
	if (GKochShowcaseDone)
	{
		if (Crossed(4.0f))
		{
			UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
		}
		return;
	}
	if (Crossed(4.0f))
	{
		HandleSettings();
	}
	if (Crossed(10.0f) && Settings)
	{
		Settings->Close();
	}
	if (Crossed(12.5f))
	{
		GKochShowcaseDone = true;
		if (APlayerController* PC = GetOwningPlayer())
		{
			PC->ConsoleCommand(TEXT("koch.AutoplayGod 2"));
			PC->ConsoleCommand(TEXT("koch.Autoplay 1")); // starts when the prologue map is in
		}
		HandlePlay();
	}
}
#endif

void UKochMainMenuWidget::BuildContinueCard(UCanvasPanel* Canvas)
{
	UKochSaveSubsystem* Saves = UKochSaveSubsystem::Get(this);
	const FKochSavedChapter* Last = Saves ? Saves->GetLastChapter() : nullptr;
	if (!Last)
	{
		return;
	}
	ContinueCard = WidgetTree->ConstructWidget<UVerticalBox>();
	UCanvasPanelSlot* CardSlot = Canvas->AddChildToCanvas(ContinueCard);
	CardSlot->SetAnchors(FAnchors(0.3f, 0.56f));
	CardSlot->SetAutoSize(true);

	ContinueCard->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, LOCTEXT("LastCheckpoint", "LAST CHECKPOINT"), KochUI::Font("BoldCondensed", 15, 350), KochUI::Amber))
		->SetPadding(FMargin(0.0f, 6.0f, 0.0f, 6.0f));
	if (UTexture2D* Image = Saves->GetChapterImage(Last->Run.CheckpointId))
	{
		UImage* Thumb = WidgetTree->ConstructWidget<UImage>();
		Thumb->SetBrushFromTexture(Image, false);
		USizeBox* ThumbSize = WidgetTree->ConstructWidget<USizeBox>();
		ThumbSize->SetWidthOverride(384.0f); // 16:9
		ThumbSize->SetHeightOverride(216.0f);
		ThumbSize->SetContent(Thumb);
		ContinueCard->AddChildToVerticalBox(ThumbSize);
	}
	ContinueCard->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, Last->Caption.ToUpper(), KochUI::Font("BoldCondensed", 26, 120), KochUI::Text))
		->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 0.0f));
	ContinueCard->AddChildToVerticalBox(KochUI::MakeText(WidgetTree, UKochChaptersWidget::FormatDate(Last->SavedAt), KochUI::Font("Regular", 15), KochUI::TextDim, false));
}

void UKochMainMenuWidget::StartLoading(TFunction<void()> Load)
{
	LoadingPlate->SetVisibility(ESlateVisibility::HitTestInvisible);
	Buttons->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (ContinueCard)
	{
		ContinueCard->SetVisibility(ESlateVisibility::Collapsed);
	}
	PendingLoad = MoveTemp(Load);
	// one frame later so the plate is on screen before the blocking load
	GetWorld()->GetTimerManager().SetTimer(OpenTimer, this, &UKochMainMenuWidget::OpenPrologue, 0.1f, false);
}

void UKochMainMenuWidget::HandlePlay()
{
	StartLoading([this]()
	{
		if (UKochSaveSubsystem* Saves = UKochSaveSubsystem::Get(this))
		{
			Saves->NewGame();
		}
		else
		{
			UGameplayStatics::OpenLevelBySoftObjectPtr(this, GetDefault<UKochUISettings>()->PrologueMap);
		}
	});
}

void UKochMainMenuWidget::HandleContinue()
{
	StartLoading([this]()
	{
		if (UKochSaveSubsystem* Saves = UKochSaveSubsystem::Get(this))
		{
			Saves->ContinueGame();
		}
	});
}

void UKochMainMenuWidget::HandleChapters()
{
	if (Chapters)
	{
		return;
	}
	Chapters = CreateWidget<UKochChaptersWidget>(GetOwningPlayer(), UKochChaptersWidget::StaticClass());
	Chapters->OnClosed.AddUObject(this, &UKochMainMenuWidget::HandleChaptersClosed);
	Chapters->OnChapterChosen.AddUObject(this, &UKochMainMenuWidget::HandleChapterChosen);
	Chapters->AddToViewport(10);
	Chapters->FocusFirst();
	Buttons->SetVisibility(ESlateVisibility::Hidden);
}

void UKochMainMenuWidget::HandleChaptersClosed()
{
	if (Chapters)
	{
		Chapters->RemoveFromParent();
		Chapters = nullptr;
	}
	Buttons->SetVisibility(ESlateVisibility::Visible);
	FocusDefault();
}

void UKochMainMenuWidget::HandleChapterChosen(FName CheckpointId)
{
	if (Chapters)
	{
		Chapters->RemoveFromParent();
		Chapters = nullptr;
	}
	StartLoading([this, CheckpointId]()
	{
		if (UKochSaveSubsystem* Saves = UKochSaveSubsystem::Get(this))
		{
			Saves->StartChapter(CheckpointId);
		}
	});
}

void UKochMainMenuWidget::OpenPrologue()
{
	if (PendingLoad)
	{
		TFunction<void()> Load = MoveTemp(PendingLoad);
		PendingLoad = nullptr;
		Load();
	}
}

void UKochMainMenuWidget::HandleSettings()
{
	if (Settings)
	{
		return;
	}
	Settings = CreateWidget<UKochSettingsWidget>(GetOwningPlayer(), UKochSettingsWidget::StaticClass());
	Settings->OnClosed.AddUObject(this, &UKochMainMenuWidget::HandleSettingsClosed);
	Settings->AddToViewport(10);
	Settings->FocusFirst();
	Buttons->SetVisibility(ESlateVisibility::Hidden);
}

void UKochMainMenuWidget::HandleSettingsClosed()
{
	if (Settings)
	{
		Settings->RemoveFromParent();
		Settings = nullptr;
	}
	Buttons->SetVisibility(ESlateVisibility::Visible);
	FocusDefault();
}

void UKochMainMenuWidget::HandleQuit()
{
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}

#undef LOCTEXT_NAMESPACE

void UKochMainMenuWidget::FocusDefault()
{
	if (FirstButton && FirstButton->GetButton())
	{
		FirstButton->GetButton()->SetKeyboardFocus();
	}
}

void UKochMainMenuWidget::HandleCredits()
{
	if (Credits)
	{
		return;
	}
	Credits = CreateWidget<UKochCreditsWidget>(GetOwningPlayer(), UKochCreditsWidget::StaticClass());
	Credits->OnFinished.AddUObject(this, &UKochMainMenuWidget::HandleCreditsClosed);
	Credits->AddToViewport(10);
	Credits->SetKeyboardFocus();
}

void UKochMainMenuWidget::HandleCreditsClosed()
{
	if (Credits)
	{
		Credits->RemoveFromParent();
		Credits = nullptr;
	}
	FocusDefault();
}
