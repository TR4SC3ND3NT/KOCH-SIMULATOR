// Short incapacitating states of an NPC: blinded (pepper spray) and staggered (hit reactions, takedown grab).
// Owner: AShooterNPC (all enemies). AI reads it: IsBlinded / IsStaggered / CanAttack, OnStatusChanged, or the actor tag BlindedTag.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "KochStatusComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FKochStatusChangedDelegate, class UKochStatusComponent*, Status);

UCLASS(ClassGroup=(Koch), meta=(BlueprintSpawnableComponent))
class KOCHSIMULATOR_API UKochStatusComponent : public UActorComponent
{
	GENERATED_BODY()

public:

	UKochStatusComponent();

	/** Blinds for Duration seconds (s); a longer remaining blind is kept. Source: who sprayed (for AI memory), may be null. */
	void Blind(float Duration, AActor* Source);

	/** Staggers for Duration seconds (s): no attacking meanwhile. A longer remaining stagger is kept. */
	void Stagger(float Duration);

	/** Ends every state at once (death). */
	void ClearAll();

	/** Cannot see or aim: pepper spray in the eyes. AI should not perceive, aim or shoot. */
	UFUNCTION(BlueprintPure, Category="Koch|Status")
	bool IsBlinded() const { return bBlinded; }

	/** Reeling from a hit; brief. AI should not shoot. */
	UFUNCTION(BlueprintPure, Category="Koch|Status")
	bool IsStaggered() const { return bStaggered; }

	/** False while blinded or staggered. AShooterNPC::StartShooting already refuses then. */
	UFUNCTION(BlueprintPure, Category="Koch|Status")
	bool CanAttack() const { return !bBlinded && !bStaggered; }

	/** Seconds of blindness left. */
	UFUNCTION(BlueprintPure, Category="Koch|Status")
	float GetBlindTimeLeft() const;

	/** Who blinded us last (weak; may be null). */
	AActor* GetBlindSource() const { return BlindSource.Get(); }

	/** Fires when blinded or staggered starts or ends. */
	UPROPERTY(BlueprintAssignable, Category="Koch|Status")
	FKochStatusChangedDelegate OnStatusChanged;

	/** Actor tag present on the owner while blinded (cheap check without this header). */
	static const FName BlindedTag;

protected:

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:

	void EndBlind();
	void EndStagger();

	FTimerHandle BlindTimer;
	FTimerHandle StaggerTimer;
	TWeakObjectPtr<AActor> BlindSource;
	bool bBlinded = false;
	bool bStaggered = false;
};
