// Incapacitating states of an NPC: blinded (pepper spray), staggered (hits, takedown grab), disarmed (arm hit dropped the gun),
// downed (dying on the floor) and surrendered (knee shot, hands up). Owner: AShooterNPC (all enemies).
// AI reads it: IsBlinded / IsStaggered / IsDisarmed / IsDowned / IsSurrendered / CanAttack, OnStatusChanged, OnWeaponDropped,
// or the actor tags BlindedTag / DyingTag / SurrenderedTag (no include needed).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "KochStatusComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FKochStatusChangedDelegate, class UKochStatusComponent*, Status);

/** Gun knocked out of the hand: where it lies (world, cm), and the gun actor (may be picked up again). */
DECLARE_MULTICAST_DELEGATE_TwoParams(FKochWeaponDroppedDelegate, class UKochStatusComponent* /*Status*/, AActor* /*Weapon*/);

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

	/** The gun left the hand (Weapon: the gun actor, lying in the world). SetDisarmed(nullptr) when it is back in hand. */
	void SetDisarmed(AActor* Weapon);

	/**
	 * Open to a finisher for Duration seconds (s): reeling from a leg or arm shot, a stab, or a flashbang (call Daze). The player's
	 * melee key then does a takedown from the front. A longer remaining window is kept.
	 */
	void SetFinishable(float Duration);

	/** Flashbang and similar: staggered and open to a finisher for Duration seconds (s). */
	void Daze(float Duration) { Stagger(Duration); SetFinishable(Duration + 0.4f); }

	/** Down and dying (no longer a fighter, not yet a corpse). */
	void SetDowned(bool bNewDowned);

	/** Kneeling with hands up. */
	void SetSurrendered(bool bNewSurrendered);

	/** Ends every state at once (death). */
	void ClearAll();

	/** Cannot see or aim: pepper spray in the eyes. AI should not perceive, aim or shoot. */
	UFUNCTION(BlueprintPure, Category="Koch|Status")
	bool IsBlinded() const { return bBlinded; }

	/** Reeling from a hit; brief. AI should not shoot. */
	UFUNCTION(BlueprintPure, Category="Koch|Status")
	bool IsStaggered() const { return bStaggered; }

	/** Reeling and open to a finisher (melee key): the HUD shows "[V] Finish". */
	UFUNCTION(BlueprintPure, Category="Koch|Status")
	bool IsFinishable() const { return bFinishable; }

	/** Gun on the floor: go for it (GetDroppedWeapon) or retreat. AShooterNPC picks it up by itself if it lies at his feet. */
	UFUNCTION(BlueprintPure, Category="Koch|Status")
	bool IsDisarmed() const { return DroppedWeapon.IsValid(); }

	/** Dying on the floor (bleeding out over seconds). Still a body to react to; the player may finish him. */
	UFUNCTION(BlueprintPure, Category="Koch|Status")
	bool IsDowned() const { return bDowned; }

	/** Gave up after a knee shot: kneels, hands up, unarmed. Not a threat until agent AI decides otherwise. */
	UFUNCTION(BlueprintPure, Category="Koch|Status")
	bool IsSurrendered() const { return bSurrendered; }

	/** False while blinded, staggered, disarmed, downed or surrendered. AShooterNPC::StartShooting already refuses then. */
	UFUNCTION(BlueprintPure, Category="Koch|Status")
	bool CanAttack() const { return !bBlinded && !bStaggered && !bDowned && !bSurrendered && !DroppedWeapon.IsValid(); }

	/** Seconds of blindness left. */
	UFUNCTION(BlueprintPure, Category="Koch|Status")
	float GetBlindTimeLeft() const;

	/** Who blinded us last (weak; may be null). */
	AActor* GetBlindSource() const { return BlindSource.Get(); }

	/** The gun lying on the floor while disarmed (null otherwise). */
	AActor* GetDroppedWeapon() const { return DroppedWeapon.Get(); }

	/** Fires when any state starts or ends. */
	UPROPERTY(BlueprintAssignable, Category="Koch|Status")
	FKochStatusChangedDelegate OnStatusChanged;

	/** Fires when an arm hit knocks the gun away (before OnStatusChanged). */
	FKochWeaponDroppedDelegate OnWeaponDropped;

	/** Actor tags present on the owner while the state lasts (cheap checks without this header). */
	static const FName BlindedTag;
	static const FName DyingTag;
	static const FName SurrenderedTag;

protected:

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:

	void EndBlind();
	void EndStagger();
	void EndFinishable();
	void SetTag(FName Tag, bool bPresent) const;

	FTimerHandle BlindTimer;
	FTimerHandle StaggerTimer;
	FTimerHandle FinishableTimer;
	TWeakObjectPtr<AActor> BlindSource;
	TWeakObjectPtr<AActor> DroppedWeapon;
	bool bBlinded = false;
	bool bStaggered = false;
	bool bFinishable = false;
	bool bDowned = false;
	bool bSurrendered = false;
};
