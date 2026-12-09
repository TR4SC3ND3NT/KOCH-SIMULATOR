// Full-screen reader for documents (note, KOCH memo, KOCH Mail). Pauses the game while open; E / Esc / Space /
// Enter / click closes it. Opened by AKochDocumentPickup through Open(). Built in C++. Owner: R4 UI.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Narrative/KochDocumentPickup.h"
#include "KochDocumentWidget.generated.h"

class UVerticalBox;

UCLASS()
class KOCHSIMULATOR_API UKochDocumentWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Shows Document to Player and pauses; null when another modal screen already owns the input. */
	static UKochDocumentWidget* Open(APlayerController* Player, const FKochDocument& Document);

	/** Unpauses and gives the mouse back to the game. */
	void Close();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	void Build(const FKochDocument& Document);

	UPROPERTY()
	TObjectPtr<UVerticalBox> Sheet;

	/** Real seconds open; ignores the key press that opened it */
	float OpenTime = 0.0f;

	/** One reader at a time */
	static TWeakObjectPtr<UKochDocumentWidget> Current;
};
