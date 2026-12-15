// Chapters screen of the main menu: one card per reached checkpoint (save thumbnail, place name, date); a click loads
// that chapter (UKochSaveSubsystem::StartChapter via OnChapterChosen). Esc or Back closes it. Built in C++. Owner: R2.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KochChaptersWidget.generated.h"

class UButton;
class UTexture2D;
class UWrapBox;
class UKochMenuButton;

DECLARE_MULTICAST_DELEGATE_OneParam(FKochChapterChosen, FName /*CheckpointId*/);
DECLARE_MULTICAST_DELEGATE(FKochChaptersClosed);

/** One chapter: thumbnail over the place name and the save date. */
UCLASS()
class KOCHSIMULATOR_API UKochChapterCard : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Call once after creating. Image may be null (a dark plate shows). */
	void Setup(FName InChapterId, const FText& Caption, const FText& Detail, UTexture2D* Image);

	FKochChapterChosen OnChosen;

	UButton* GetButton() const { return Button; }

protected:
	virtual void NativeOnInitialized() override;

private:
	UFUNCTION()
	void HandleClicked();

	UFUNCTION()
	void HandleHovered();

	FName ChapterId;

	UPROPERTY()
	TObjectPtr<UButton> Button;

	UPROPERTY()
	TObjectPtr<class UImage> Thumbnail;

	UPROPERTY()
	TObjectPtr<class UTextBlock> CaptionText;

	UPROPERTY()
	TObjectPtr<class UTextBlock> DetailText;
};

UCLASS()
class KOCHSIMULATOR_API UKochChaptersWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	FKochChapterChosen OnChapterChosen;
	FKochChaptersClosed OnClosed;

	/** Keyboard / gamepad focus on the first card (call after adding to the screen). */
	void FocusFirst();

	/** "12.12.2026 18:40" in local time. */
	static FText FormatDate(const FDateTime& Time);

protected:
	virtual void NativeOnInitialized() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	void HandleChosen(FName CheckpointId);
	void Close();

	UPROPERTY()
	TObjectPtr<UWrapBox> Cards;

	UPROPERTY()
	TObjectPtr<UKochChapterCard> FirstCard;

	UPROPERTY()
	TObjectPtr<UKochMenuButton> BackButton;
};
