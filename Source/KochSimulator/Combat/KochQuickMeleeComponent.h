// Quick melee on its own key (V, mouse thumb button or right stick click; F is the flashbang) for the player, whatever is in hand: a knife flashes in for a stab,
// or for a takedown / finisher when the man in front is reeling, blinded, unaware or turned away ("[V] Finish" prompt).
// The gun in hand is hidden meanwhile and cannot fire. With the knife already in hand, the key simply uses it.
// Owner: AShooterCharacter (one line in its constructor). Input is bound here (own action, mapping context and input component).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "KochQuickMeleeComponent.generated.h"

class AController;
class AKochKnife;
class APawn;
class UEnhancedInputComponent;
class UInputAction;
class UInputComponent;
class UInputMappingContext;
class UKochFinishPromptWidget;

UCLASS(ClassGroup=(Koch), meta=(BlueprintSpawnableComponent))
class KOCHSIMULATOR_API UKochQuickMeleeComponent : public UActorComponent
{
	GENERATED_BODY()

public:

	UKochQuickMeleeComponent();

	/** The melee key: stab, takedown or finisher. */
	void QuickMelee();

	/** True while a quick stab or takedown is playing. */
	bool IsBusy() const { return bBusy; }

protected:

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Knife used for quick melee. Default: /Game/KochSimulator/Combat/Items/BP_KochKnife (falls back to the bare AKochKnife). */
	UPROPERTY(EditAnywhere, Category="Quick Melee")
	TSoftClassPtr<AKochKnife> KnifeClass;

	/** Optional input assets; empty: created in code with V, the mouse thumb button and the right stick click. */
	UPROPERTY(EditAnywhere, Category="Quick Melee")
	TObjectPtr<UInputAction> MeleeAction;

	UPROPERTY(EditAnywhere, Category="Quick Melee")
	TObjectPtr<UInputMappingContext> MappingContext;

	/** Seconds between prompt checks (one sphere sweep each). */
	UPROPERTY(EditAnywhere, Category="Quick Melee", meta=(ClampMin=0.02, Units="s"))
	float PromptInterval = 0.1f;

private:

	UFUNCTION()
	void HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

	void SetupForPlayer();
	void TearDown();
	void UpdatePrompt();
	void CheckFinished();
	void EndQuickMelee();

	/** The knife the player holds through the inventory, if that is what is in hand. */
	AKochKnife* GetHeldKnife() const;

	/** Hides / shows the gun in hand and keeps it from firing while the quick knife works. */
	void SetGunLowered(bool bLowered);

	UPROPERTY(Transient)
	TObjectPtr<AKochKnife> QuickKnife;

	UPROPERTY(Transient)
	TObjectPtr<UEnhancedInputComponent> MeleeInput;

	/** Pushed on top while a takedown plays: blocks fire, move and look below it (the takedown drives the view). */
	UPROPERTY(Transient)
	TObjectPtr<UInputComponent> BlockerInput;

	UPROPERTY(Transient)
	TObjectPtr<UKochFinishPromptWidget> Prompt;

	TWeakObjectPtr<AActor> LoweredGun;
	FTimerHandle PromptTimer;
	FTimerHandle FinishTimer;
	bool bBusy = false;
	bool bSetUp = false;
};
