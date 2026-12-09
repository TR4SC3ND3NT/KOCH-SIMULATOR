// KOCH UI look shared by the menus, settings, HUD and cards: colours, fonts, plates and text helpers.
// Widgets are built in C++ (no designer trees), so every UI class uses these to stay consistent. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"

class UTextBlock;
class UWidgetTree;

namespace KochUI
{
	/** HUD amber #FFB000 (sRGB). */
	KOCHSIMULATOR_API extern const FLinearColor Amber;
	/** Main text: warm off-white, never pure white. */
	KOCHSIMULATOR_API extern const FLinearColor Text;
	/** Secondary text: labels, hints. */
	KOCHSIMULATOR_API extern const FLinearColor TextDim;
	/** Alarm / death red. */
	KOCHSIMULATOR_API extern const FLinearColor Danger;
	/** Plates behind HUD text. */
	KOCHSIMULATOR_API extern const FLinearColor Plate;
	/** Menu backgrounds. */
	KOCHSIMULATOR_API extern const FLinearColor Charcoal;

	/** Roboto typefaces shipped with the engine: Black, Bold, BoldCondensed, Medium, Regular, Light. */
	KOCHSIMULATOR_API FSlateFontInfo Font(const FName Typeface, int32 Size, int32 LetterSpacing = 0);

	/** Flat colour brush (rounded when Radius > 0). */
	KOCHSIMULATOR_API FSlateBrush Brush(const FLinearColor& Color, float Radius = 0.0f);

	/** Button style: invisible at rest, a tinted plate on hover/press. */
	KOCHSIMULATOR_API FButtonStyle ButtonStyle(const FLinearColor& HoverTint, float Radius = 2.0f);

	/** A text block with font, colour and a soft drop shadow (readable over the 3D view). */
	KOCHSIMULATOR_API UTextBlock* MakeText(UWidgetTree* Tree, const FText& Content, const FSlateFontInfo& InFont, const FLinearColor& Color, bool bShadow = true);

	/** Menu hover / click sound (plays while paused). */
	KOCHSIMULATOR_API void PlayUISound(const UObject* WorldContext, bool bClick);
}
