// Prologue story flow: intro card, objectives driven by story events, Ink dialogue per event, end card.
// Runs only on the prologue map (UKochUISettings::PrologueMap). Gameplay code fires the events through
// UKochNarrativeSubsystem::NotifyStoryEvent; AShooterPlayerController shows the cards this asks for. Owner: R4 story.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochStoryFlowSubsystem.generated.h"

class UKochInkDialogue;

UENUM()
enum class EKochStoryCard : uint8
{
	Intro,
	PrologueEnd
};

DECLARE_MULTICAST_DELEGATE_OneParam(FKochStoryCardRequest, EKochStoryCard);

UCLASS()
class KOCHSIMULATOR_API UKochStoryFlowSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Null outside game/PIE worlds. */
	static UKochStoryFlowSubsystem* Get(const UObject* WorldContextObject);

	/** True on the prologue map. */
	bool IsActive() const { return bActive; }

	/** True if World is the prologue map (UKochUISettings::PrologueMap). */
	static bool IsPrologueWorld(const UWorld& World);

	/** Ink dialogue of the prologue (null off the prologue map). */
	UKochInkDialogue* GetDialogue() const { return Dialogue; }

	/** True once per map load while the intro card is due (false with koch.SkipIntro 1). */
	bool ConsumeIntro();

	/** The intro card closed (or was skipped): first objective, story event "Prologue.Start". */
	void IntroFinished();

	/** Title and body of a card. */
	static void GetCardText(EKochStoryCard Card, FText& OutTitle, FText& OutBody);

	/** A card should show now (Prologue.End). */
	FKochStoryCardRequest OnCardRequested;

	/** Story events that mark progress (rows of the playtest log's time-per-beat). */
	static bool IsBeat(FName EventName);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	UFUNCTION()
	void HandleStoryEvent(FName EventName);

	UPROPERTY(Transient)
	TObjectPtr<UKochInkDialogue> Dialogue;

	/** Waiting for the Prologue.End outro cutscene before the end card. */
	FDelegateHandle OutroHandle;

	bool bActive = false;
	bool bIntroPending = false;
	bool bIntroDone = false;
};
