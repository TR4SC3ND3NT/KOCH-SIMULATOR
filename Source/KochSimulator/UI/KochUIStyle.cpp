// See KochUIStyle.h.

#include "UI/KochUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "Styling/CoreStyle.h"
#include "UI/KochGameUserSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

namespace KochUI
{
	const FLinearColor Amber(FColor(255, 176, 0));
	const FLinearColor Text(FColor(232, 228, 218));
	const FLinearColor TextDim(FColor(150, 146, 138));
	const FLinearColor Danger(FColor(214, 48, 38));
	const FLinearColor Plate(0.0f, 0.0f, 0.0f, 0.55f);
	const FLinearColor Charcoal(FColor(12, 12, 14));

	FSlateFontInfo Font(const FName Typeface, int32 Size, int32 LetterSpacing)
	{
		FSlateFontInfo Info = FCoreStyle::GetDefaultFontStyle(Typeface, Size);
		Info.LetterSpacing = LetterSpacing;
		return Info;
	}

	FSlateBrush Brush(const FLinearColor& Color, float Radius)
	{
		FSlateBrush Result;
		Result.DrawAs = Radius > 0.0f ? ESlateBrushDrawType::RoundedBox : ESlateBrushDrawType::Box;
		Result.TintColor = FSlateColor(Color);
		if (Radius > 0.0f)
		{
			Result.OutlineSettings = FSlateBrushOutlineSettings(Radius);
		}
		return Result;
	}

	FButtonStyle ButtonStyle(const FLinearColor& HoverTint, float Radius)
	{
		FSlateBrush None;
		None.DrawAs = ESlateBrushDrawType::NoDrawType;

		FButtonStyle Style;
		Style.SetNormal(None);
		Style.SetHovered(Brush(HoverTint, Radius));
		Style.SetPressed(Brush(HoverTint * FLinearColor(1.0f, 1.0f, 1.0f, 1.8f), Radius));
		Style.SetDisabled(None);
		Style.SetNormalPadding(FMargin(0.0f));
		Style.SetPressedPadding(FMargin(0.0f));
		return Style;
	}

	UTextBlock* MakeText(UWidgetTree* Tree, const FText& Content, const FSlateFontInfo& InFont, const FLinearColor& Color, bool bShadow)
	{
		UTextBlock* Block = Tree->ConstructWidget<UTextBlock>();
		Block->SetText(Content);
		Block->SetFont(InFont);
		Block->SetColorAndOpacity(FSlateColor(Color));
		if (bShadow)
		{
			Block->SetShadowOffset(FVector2D(1.0, 1.5));
			Block->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.7f));
		}
		return Block;
	}
}

void KochUI::PlayUISound(const UObject* WorldContext, bool bClick)
{
	if (USoundBase* Sound = UKochGameUserSettings::Get()->GetUISound(bClick))
	{
		UGameplayStatics::PlaySound2D(WorldContext, Sound, bClick ? 0.8f : 0.45f);
	}
}
