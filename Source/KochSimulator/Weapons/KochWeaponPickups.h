// Guns dropped by dead enemies become pickups: look at the gun and press E (UKochInteractionSubsystem prompt) to take
// the player version of it (UKochInventoryComponent::PickupVersions maps enemy gun -> player gun), or, if the hero
// already has that gun, its ammunition. Registered by AShooterWeapon when its AI holder dies. No tick: prompts are
// refreshed when a gun drops and when the player's inventory changes.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochWeaponPickups.generated.h"

class AShooterWeapon;
class UKochInventoryComponent;
class APawn;

UCLASS()
class KOCHSIMULATOR_API UKochWeaponPickupSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:

	/** Gun whose holder died; gets an interaction prompt while there is something to take from it. */
	void RegisterDrop(AShooterWeapon* Gun);

	/** Takes the gun or its rounds for User. True if anything was taken. */
	bool TakeFrom(AShooterWeapon* Gun, APawn* User);

	/** Rounds a dropped gun gives besides its magazine: one spare magazine of the player version. */
	static constexpr int32 SpareMagazines = 1;

	/** At most this many dropped guns keep a prompt; the oldest stop being pickups (corpses are capped too). */
	static constexpr int32 MaxDrops = 24;

protected:

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Deinitialize() override;

private:

	/** Interaction key pressed while the prompt showed Target. */
	void HandleInteract(AActor* Target, APawn* User);

	/** Rewrites the "Prompt:" tag of every dropped gun for the current player inventory. */
	void RefreshPrompts();

	/** What the prompt should say for Gun (empty: nothing to take). */
	FText PromptFor(const AShooterWeapon* Gun, const UKochInventoryComponent* Inventory) const;

	/** The local player's inventory; (re)binds its change delegate after a respawn. */
	UKochInventoryComponent* GetPlayerInventory();

	static void SetPromptTag(AActor* Actor, const FText& Prompt);

	TArray<TWeakObjectPtr<AShooterWeapon>> Drops;

	TWeakObjectPtr<UKochInventoryComponent> BoundInventory;
	FDelegateHandle InventoryHandle;
	FDelegateHandle InteractHandle;
};
