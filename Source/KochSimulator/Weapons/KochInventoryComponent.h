// The player's arsenal: one slot per EKochItemSlot (1 rifle, 2 pistol, 3 knife, 4 pepper spray, 5 shotgun, 6 SMG,
// 7 LMG), each holding an AShooterWeapon gun or an IKochEquippable item. Owner: AShooterCharacter, which routes
// LMB / R / Q / swap input here. Keys 1-7 pick a slot, the wheel steps through the filled ones, B switches the fire
// mode, G / F throw a frag / flashbang (counts, no slot switch). Drawing and holstering take time and block use; a key
// pressed meanwhile is queued, so the switch happens as soon as the hands are free.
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
class AKochThrowable;
class USoundBase;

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

	/** Binds the slot keys, wheel, fire-mode and throw keys; adds the mapping context. Call from the owner's SetupPlayerInputComponent. */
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

	/** True while the rifle being holstered goes back into the guitar case (until the gun is put away; the zip follows). */
	bool IsPacking() const { return bPacking; }

	AShooterWeapon* GetWeaponInSlot(EKochItemSlot Slot) const;

	/** The carried gun of exactly this class (or a child of it), if any. */
	AShooterWeapon* FindWeapon(TSubclassOf<AShooterWeapon> WeaponClass) const;

	/** Player gun to give for a dropped gun of DroppedClass (PickupVersions, most specific parent wins); null: none. */
	TSubclassOf<AShooterWeapon> FindPickupVersion(const UClass* DroppedClass) const;

	/** Starts throwing a frag (bFlashbang false) or a flashbang, if one is left and the last throw is done: the off-hand
	 *  winds up (animated by UKochTrueFirstPersonComponent) and lets go after ThrowWindup. */
	UFUNCTION(BlueprintCallable, Category="Inventory")
	bool Throw(bool bFlashbang);

	/** Seconds since the current throw started (wind-up, release, follow-through); negative when none is under way. */
	float GetThrowTime() const;
	bool IsThrowingFlashbang() const { return bThrowFlashbang; }
	TSubclassOf<AKochThrowable> GetThrowableClass(bool bFlashbang) const { return bFlashbang ? FlashbangClass : FragClass; }
	float GetThrowWindup() const { return ThrowWindup; }
	float GetThrowRecover() const { return ThrowRecover; }
	const FVector& GetThrowReleaseOffset() const { return ThrowReleaseOffset; }

	int32 GetThrowableCount(bool bFlashbang) const { return bFlashbang ? Flashbangs : Frags; }

	/** Adds throwables up to MaxThrowables of each kind; returns how many were taken. */
	int32 AddThrowables(bool bFlashbang, int32 Count);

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

	/** Enemy gun class -> the player gun the hero gets from it (UKochWeaponPickupSubsystem). Children of a key match it. */
	UPROPERTY(EditAnywhere, Category="Inventory")
	TMap<TSubclassOf<AShooterWeapon>, TSubclassOf<AShooterWeapon>> PickupVersions;

	UPROPERTY(EditAnywhere, Category="Throwables")
	TSubclassOf<AKochThrowable> FragClass;

	UPROPERTY(EditAnywhere, Category="Throwables")
	TSubclassOf<AKochThrowable> FlashbangClass;

	/** Carried at the start. */
	UPROPERTY(EditAnywhere, Category="Throwables", meta=(ClampMin=0))
	int32 StartingFrags = 2;

	UPROPERTY(EditAnywhere, Category="Throwables", meta=(ClampMin=0))
	int32 StartingFlashbangs = 2;

	/** Most of each kind the hero can carry. */
	UPROPERTY(EditAnywhere, Category="Throwables", meta=(ClampMin=1))
	int32 MaxThrowables = 4;

	/** Throw speed along the view (cm/s; an overhand throw ~15-20 m/s) plus a little lift so it arcs. */
	UPROPERTY(EditAnywhere, Category="Throwables", meta=(ClampMin=0, Units="cm/s"))
	float ThrowSpeed = 1700.0f;

	UPROPERTY(EditAnywhere, Category="Throwables", meta=(ClampMin=0, Units="cm/s"))
	float ThrowLift = 250.0f;

	/** No count: G and F always throw (the counts shown stay at their start values). */
	UPROPERTY(EditAnywhere, Category="Throwables")
	bool bUnlimitedThrowables = true;

	/** From the key press to the throwable leaving the hand (s): the off-hand brings it up behind the head and swings. */
	UPROPERTY(EditAnywhere, Category="Throwables", meta=(ClampMin=0.05, Units="s"))
	float ThrowWindup = 0.55f;

	/** Follow-through after the release until the hand is back (s). */
	UPROPERTY(EditAnywhere, Category="Throwables", meta=(ClampMin=0.05, Units="s"))
	float ThrowRecover = 0.35f;

	/** Where the throwable leaves the hand, in the view's space (cm: forward, right, up): the left hand above the gun. */
	UPROPERTY(EditAnywhere, Category="Throwables")
	FVector ThrowReleaseOffset = FVector(40.0, -12.0, 2.0);

	/** Seconds between throws (pin, wind-up, release); at least wind-up + follow-through. */
	UPROPERTY(EditAnywhere, Category="Throwables", meta=(ClampMin=0, Units="s"))
	float ThrowCooldown = 0.9f;

	/** Pin pull and throw swish, played at the hand. */
	UPROPERTY(EditAnywhere, Category="Throwables")
	TObjectPtr<USoundBase> ThrowSound;

	/** Optional input assets; any left empty is created in code with the default keys (1-7, wheel, B, G, F). */
	UPROPERTY(EditAnywhere, Category="Input")
	TArray<TObjectPtr<UInputAction>> SlotActions;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> NextAction;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> PreviousAction;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> FireModeAction;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> ThrowFragAction;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> ThrowFlashbangAction;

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
	void SelectSlot5() { SelectSlot(EKochItemSlot::Shotgun); }
	void SelectSlot6() { SelectSlot(EKochItemSlot::SMG); }
	void SelectSlot7() { SelectSlot(EKochItemSlot::Heavy); }
	void ThrowFrag() { Throw(false); }
	void ThrowFlashbang() { Throw(true); }

	int32 Frags = 0;
	int32 Flashbangs = 0;
	double LastThrowTime = -100.0;

	/** The throw under way: started at ThrowStartTime, released by ThrowTimer. */
	void ReleaseThrow();
	FTimerHandle ThrowTimer;
	double ThrowStartTime = -100.0;
	bool bThrowFlashbang = false;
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

	/** The draw clip for the current rig: the body's in true first person, else the arms rig's. */
	UAnimMontage* DrawMontageFor(const class UKochWeaponData* Data) const;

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
