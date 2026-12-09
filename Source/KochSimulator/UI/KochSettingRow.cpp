// See KochSettingRow.h.

#include "UI/KochSettingRow.h"
#include "UI/KochUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"

namespace
{
	constexpr float SettingRowLabelWidth = 300.0f; // slate units
	constexpr float SettingRowValueWidth = 380.0f;
}

void UKochSettingRow::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	UBorder* Root = WidgetTree->ConstructWidget<UBorder>();
	Root->SetBrush(KochUI::Brush(FLinearColor(1.0f, 1.0f, 1.0f, 0.03f), 2.0f));
	Root->SetPadding(FMargin(16.0f, 6.0f));
	WidgetTree->RootWidget = Root;
	RowPlate = Root;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
	Root->SetContent(Row);

	LabelText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("Medium", 17), KochUI::Text, false);
	USizeBox* LabelSize = WidgetTree->ConstructWidget<USizeBox>();
	LabelSize->SetWidthOverride(SettingRowLabelWidth);
	LabelSize->SetContent(LabelText);
	Row->AddChildToHorizontalBox(LabelSize)->SetVerticalAlignment(VAlign_Center);

	UHorizontalBoxSlot* Spacer = Row->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USizeBox>());
	Spacer->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	ValueBox = WidgetTree->ConstructWidget<UHorizontalBox>();
	USizeBox* ValueSize = WidgetTree->ConstructWidget<USizeBox>();
	ValueSize->SetWidthOverride(SettingRowValueWidth);
	ValueSize->SetHeightOverride(34.0f);
	ValueSize->SetContent(ValueBox);
	Row->AddChildToHorizontalBox(ValueSize)->SetVerticalAlignment(VAlign_Center);

	ValueText = KochUI::MakeText(WidgetTree, FText::GetEmpty(), KochUI::Font("Bold", 16), KochUI::Amber, false);
	ValueText->SetJustification(ETextJustify::Center);
}

UButton* UKochSettingRow::MakeArrow(const FText& Glyph)
{
	UButton* Arrow = WidgetTree->ConstructWidget<UButton>();
	Arrow->SetStyle(KochUI::ButtonStyle(KochUI::Amber.CopyWithNewOpacity(0.15f), 3.0f));
	Arrow->SetBackgroundColor(FLinearColor::White);
	UTextBlock* GlyphText = KochUI::MakeText(WidgetTree, Glyph, KochUI::Font("Bold", 18), KochUI::Text, false);
	GlyphText->SetJustification(ETextJustify::Center);
	USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>();
	Size->SetWidthOverride(36.0f);
	Size->SetContent(GlyphText);
	Arrow->SetContent(Size);
	return Arrow;
}

void UKochSettingRow::InitChoice(const FText& Label, TArray<FText> InOptions, int32 Index, TFunction<void(int32)> OnChanged)
{
	LabelText->SetText(Label);
	OnChoice = MoveTemp(OnChanged);

	PrevButton = MakeArrow(FText::FromString(TEXT("<")));
	PrevButton->OnClicked.AddDynamic(this, &UKochSettingRow::HandlePrev);
	NextButton = MakeArrow(FText::FromString(TEXT(">")));
	NextButton->OnClicked.AddDynamic(this, &UKochSettingRow::HandleNext);

	ValueBox->AddChildToHorizontalBox(PrevButton);
	UHorizontalBoxSlot* TextSlot = ValueBox->AddChildToHorizontalBox(ValueText);
	TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	TextSlot->SetVerticalAlignment(VAlign_Center);
	TextSlot->SetHorizontalAlignment(HAlign_Center);
	ValueBox->AddChildToHorizontalBox(NextButton);

	SetOptions(MoveTemp(InOptions), Index);
}

void UKochSettingRow::InitSlider(const FText& Label, float Min, float Max, float StepSize, float Value, TFunction<FText(float)> InFormat, TFunction<void(float)> OnChanged)
{
	LabelText->SetText(Label);
	Format = MoveTemp(InFormat);
	OnSlider = MoveTemp(OnChanged);

	Slider = WidgetTree->ConstructWidget<USlider>();
	Slider->SetMinValue(Min);
	Slider->SetMaxValue(Max);
	Slider->SetStepSize(StepSize);
	SliderStep = StepSize;
	Slider->SetSliderBarColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.25f));
	Slider->SetSliderHandleColor(KochUI::Amber);
	Slider->OnValueChanged.AddDynamic(this, &UKochSettingRow::HandleSlider);

	UHorizontalBoxSlot* SliderSlot = ValueBox->AddChildToHorizontalBox(Slider);
	SliderSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	SliderSlot->SetVerticalAlignment(VAlign_Center);
	SliderSlot->SetPadding(FMargin(8.0f, 0.0f));
	USizeBox* ValueSize = WidgetTree->ConstructWidget<USizeBox>();
	ValueSize->SetWidthOverride(80.0f);
	ValueSize->SetContent(ValueText);
	ValueBox->AddChildToHorizontalBox(ValueSize)->SetVerticalAlignment(VAlign_Center);

	SetSliderValue(Value);
}

void UKochSettingRow::SetOptions(TArray<FText> InOptions, int32 Index)
{
	Options = MoveTemp(InOptions);
	SetIndex(Index);
	const bool bChoice = Options.Num() > 1;
	if (PrevButton && NextButton)
	{
		PrevButton->SetIsEnabled(bChoice);
		NextButton->SetIsEnabled(bChoice);
	}
}

void UKochSettingRow::SetIndex(int32 Index)
{
	if (Options.IsEmpty())
	{
		return;
	}
	CurrentIndex = FMath::Clamp(Index, 0, Options.Num() - 1);
	ValueText->SetText(Options[CurrentIndex]);
}

void UKochSettingRow::SetSliderValue(float Value)
{
	if (Slider)
	{
		Slider->SetValue(Value);
		ValueText->SetText(Format ? Format(Value) : FText::AsNumber(Value));
	}
}

void UKochSettingRow::Step(int32 Delta)
{
	if (Options.Num() < 2)
	{
		return;
	}
	SetIndex((CurrentIndex + Delta + Options.Num()) % Options.Num());
	if (OnChoice)
	{
		OnChoice(CurrentIndex);
	}
}

void UKochSettingRow::HandlePrev()
{
	KochUI::PlayUISound(this, true);
	Step(-1);
}

void UKochSettingRow::HandleNext()
{
	KochUI::PlayUISound(this, true);
	Step(1);
}

void UKochSettingRow::HandleSlider(float Value)
{
	ValueText->SetText(Format ? Format(Value) : FText::AsNumber(Value));
	if (OnSlider)
	{
		OnSlider(Value);
	}
}

// keyboard / gamepad: Up/Down move between rows (Slate navigation), Left/Right change the focused row's value
FReply UKochSettingRow::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	const int32 Delta = (Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::A) ? -1
		: (Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right || Key == EKeys::D) ? 1 : 0;
	if (Delta == 0)
	{
		return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
	}
	if (Slider)
	{
		const float Value = FMath::Clamp(Slider->GetValue() + Delta * SliderStep, Slider->GetMinValue(), Slider->GetMaxValue());
		Slider->SetValue(Value);
		HandleSlider(Value);
	}
	else
	{
		Step(Delta);
		KochUI::PlayUISound(this, true);
	}
	return FReply::Handled();
}

void UKochSettingRow::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);
	RowPlate->SetBrushColor(KochUI::Amber.CopyWithNewOpacity(0.12f));
}

void UKochSettingRow::NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnRemovedFromFocusPath(InFocusEvent);
	RowPlate->SetBrushColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.03f));
}

void UKochSettingRow::FocusValue()
{
	if (Slider)
	{
		Slider->SetKeyboardFocus();
	}
	else if (NextButton)
	{
		NextButton->SetKeyboardFocus();
	}
}
