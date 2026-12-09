// The player's arsenal: four slots (Primary = the rifle, Sidearm, Melee, Tool), each holding an AShooterWeapon gun or an
// IKochEquippable item (knife, pepper spray). Owner: AShooterCharacter, which routes LMB / R / Q / swap input here.
// Keys 1-4 pick a slot, the wheel steps through the filled ones, B switches the fire mode. Drawing and holstering take
// time and block use; a key pressed meanwhile is queued, so the switch happens as soon as the hands are free.
// The rifle starts packed in the guitar case (UKochGuitarCaseComponent): drawing it then unzips the case first, and the
// holster key (Q) packs it back; switching to another slot only slings it (fast).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Player/KochEquippable.h"
#include "KochInventoryComponent.generated.h"

class AShooterCharacter;
class AShooterWeapon;
class IKochEquippable;
class UAnimMontage;
class UEnhancedInputComponent;
class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;
class UInputMappingContext;
class UKochGuitarCaseComponent;
class UKochStanceComponent;

UENUM(BlueprintType)
enum class EKochHandsState : uint8
{
	/** Nothing in hand. */
	Empty,
	/** Bringing an item up (case unzip included); use is blocked. */
	Drawing,
	/** In hand and usable. */
	Ready,
	/** Putting it away (case zip included); use is blocked. */
	Holstering
};

/** One inventory slot: a gun or an equippable item, never both. */
USTRUCT()
struct FKochInventorySlot
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TObjectPtr<AShooterWeapon> Weapon;

	/** Implements IKochEquippable. */
	UPROPERTY(Transient)
	TObjectPtr<AActor> Item;

	bool IsEmpty() const { return !Weapon && !Item; }
};

DECLARE_MULTICAST_DELEGATE(FKochInventoryChanged);

UCLASS(ClassGroup=(Koch), meta=(BlueprintSpawnableComponent))
class KOCHSIMULATOR_API UKochInventoryComponent : public UActorComponent
{
	GENERATED_BODY()

public:

	UKochInventoryComponent();

	/** Binds 1-4, wheel and the fire-mode key; adds the mapping context. Call from the owner's SetupPlayerInputComponent. */
	void SetupInput(UEnhancedInputComponent* Input);

	/** Spawns StartingLoadout plus ExtraClass (the character's starter weapon) into their slots, all put away. */
	void GrantStartingLoadout(TSubclassOf<AActor> ExtraClass);

	/** Adds a gun to its slot (replacing a different gun there). Already owned: returns the owned one. bSelect draws it. */
	AShooterWeapon* AddWeapon(TSubclassOf<AShooterWeapon> WeaponClass, bool bSelect);

	/** Adds an IKochEquippable actor class to its slot (replacing what is there). */
	AActor* AddItem(TSubclassOf<AActor> ItemClass, bool bSelect);

	/** Draws the slot's content (switching away from what is in hand first). Empty slot: nothing. */
	UFUNCTION(BlueprintCallable, Category="Inventory")
	void SelectSlot(EKochItemSlot Slot);

	/** Next (+1) / previous (-1) filled slot. */
	UFUNCTION(BlueprintCallable, Category="Inventory")
	void SelectAdjacent(int32 Direction);

	/** Puts away what is in hand (the rifle goes back into the case), or draws the last held slot. */
	UFUNCTION(BlueprintCallable, Category="Inventory")
	void ToggleHolster();

	/** LMB pressed / released: fires the gun or uses the item. A press during a draw fires once the gun is up, if still held. */
	void StartUse();
	void StopUse();

	void Reload();
	void CycleFireMode();

	/** Owner died: everything stops and is put away at once. */
	void HandleOwnerDeath();

	/** The gun in hand (drawing, ready or holstering); null for items or empty hands. */
	AShooterWeapon* GetHeldWeapon() const;

	/** The item in hand, if it is not a gun. */
	AActor* GetHeldItem() const;

	/** Anything in hand or on its way in / out. */
	bool HasAnythingInHand() const { return State != EKochHandsState::Empty; }

	EKochHandsState GetHandsState() const { return State; }

	/** True while the rifle is packed in the guitar case. */
	bool IsPrimaryInCase() const { return bPrimaryInCase; }

	AShooterWeapon* GetWeaponInSlot(EKochItemSlot Slot) const;

	/** Contents or hands changed (HUD). */
	FKochInventoryChanged OnInventoryChanged;

protected:

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Items (IKochEquippable actor classes, or guns) the player starts with, besides the character's StarterWeaponClass. */
	UPROPERTY(EditAnywhere, Category="Inventory")
	TArray<TSubclassOf<AActor>> StartingLoadout;

	/** The rifle starts packed in the guitar case (needs a UKochGuitarCaseComponent on the owner). */
	UPROPERTY(EditAnywhere, Category="Inventory")
	bool bPrimaryStartsInCase = true;

	/** Seconds to put an item (not a gun) away. */
	UPROPERTY(EditAnywhere, Category="Inventory", meta=(ClampMin=0, ClampMax=2, Units="s"))
	float ItemHolsterTime = 0.25f;

	/** Optional input assets; any left empty is created in code with the default keys (1-4, wheel, B). */
	UPROPERTY(EditAnywhere, Category="Input")
	TArray<TObjectPtr<UInputAction>> SlotActions;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> NextAction;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> PreviousAction;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> FireModeAction;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputMappingContext> MappingContext;

	/** Above the template contexts (0), same as the stance context. */
	UPROPERTY(EditAnywhere, Category="Input")
	int32 MappingPriority = 1;

private:

	void SelectSlot1() { SelectSlot(EKochItemSlot::Primary); }
	void SelectSlot2() { SelectSlot(EKochItemSlot::Sidearm); }
	void SelectSlot3() { SelectSlot(EKochItemSlot::Melee); }
	void SelectSlot4() { SelectSlot(EKochItemSlot::Tool); }
	void SelectNext() { SelectAdjacent(1); }
	void SelectPrevious() { SelectAdjacent(-1); }

	/** Slot a gun belongs in: its data, else the first free of Primary / Sidearm. */
	EKochItemSlot SlotForWeapon(const AShooterWeapon* Weapon) const;

	/** Removes and destroys what the slot holds (must not be in hand). */
	void ClearSlot(int32 Index);

	void StartDraw(int32 Index);
	/** Second half of a draw (after the case is open): the item comes up. */
	void RaiseActive();
	void FinishDraw();
	void StartHolster(bool bPackIntoCase);
	void FinishHolster();
	void FinishPack();
	/** Hands are free: go on with the queued slot, if any. */
	void RunPending();

	/** Plays a montage on both character meshes; negative rate plays it backwards from the end. */
	void PlayMontage(UAnimMontage* Montage, float Rate) const;

	IKochEquippable* GetEquippable(AActor* Item) const;

	/** Stops and hides what is in hand without any draw / holster time. */
	void EmptyHandsAtOnce();

	void SetState(EKochHandsState NewState);

	UPROPERTY(Transient)
	TObjectPtr<AShooterCharacter> Character;

	UPROPERTY(Transient)
	TObjectPtr<UKochStanceComponent> Stance;

	UPROPERTY(Transient)
	TObjectPtr<UKochGuitarCaseComponent> GuitarCase;

	/** Indexed by EKochItemSlot. */
	UPROPERTY(Transient)
	TArray<FKochInventorySlot> Slots;

	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> InputSubsystem;

	EKochHandsState State = EKochHandsState::Empty;

	/** Slot in hand (valid unless Empty) and the one drawn last (for the holster key). */
	int32 ActiveIndex = INDEX_NONE;
	int32 LastIndex = INDEX_NONE;

	/** Slot to draw once the hands are free; INDEX_NONE: stay empty. */
	int32 PendingIndex = INDEX_NONE;

	/** Holster key pressed during a draw: put it away again once it is up. */
	bool bHolsterAfterDraw = false;

	/** The current holster ends with the rifle packed into the case. */
	bool bPacking = false;

	bool bPrimaryInCase = false;

	/** LMB is down (a gun that comes up while it is held starts firing). */
	bool bUseHeld = false;

	FTimerHandle TransitionTimer;
};
