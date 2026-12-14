// See KochInventoryComponent.h.

#include "Weapons/KochInventoryComponent.h"
#include "Weapons/KochGuitarCaseComponent.h"
#include "Weapons/KochWeaponData.h"
#include "Player/KochStanceComponent.h"
#include "ShooterCharacter.h"
#include "ShooterWeapon.h"
#include "KochSimulator.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "TimerManager.h"
#include "Weapons/KochTestEquippable.h"
#include "Weapons/KochThrowable.h"
#include "Player/KochViewMotionComponent.h"
#include "Sound/SoundBase.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

namespace KochInventory
{
	/** One per EKochItemSlot value. */
	constexpr int32 NumSlots = static_cast<int32>(EKochItemSlot::Throwable) + 1;

	/** Slots with a number key (1-7); throwables have their own keys. */
	constexpr int32 NumKeySlots = static_cast<int32>(EKochItemSlot::Heavy) + 1;

	const FName PlayerNoiseTag(TEXT("Player"));

	/** koch.GiveItem [class path]: testing aid for items without a pickup yet (agent items, the test box). */
	void GiveItem(const TArray<FString>& Args, UWorld* World)
	{
		const AShooterCharacter* Player = Cast<AShooterCharacter>(UGameplayStatics::GetPlayerPawn(World, 0));
		UKochInventoryComponent* Inventory = Player ? Player->GetInventory() : nullptr;
		if (!Inventory)
		{
			UE_LOG(LogKochSimulator, Warning, TEXT("koch.GiveItem: no player inventory"));
			return;
		}
		UClass* Class = Args.Num() > 0 ? LoadClass<AActor>(nullptr, *Args[0]) : AKochTestEquippable::StaticClass();
		if (!Class)
		{
			UE_LOG(LogKochSimulator, Warning, TEXT("koch.GiveItem: no actor class at %s (use /Game/.../BP_X.BP_X_C)"), *Args[0]);
			return;
		}
		if (Class->IsChildOf(AShooterWeapon::StaticClass()))
		{
			Inventory->AddWeapon(Class, true);
		}
		else
		{
			Inventory->AddItem(Class, true);
		}
	}

	FAutoConsoleCommandWithWorldAndArgs GiveItemCommand(
		TEXT("koch.GiveItem"),
		TEXT("Testing: puts an item or gun into the player's inventory and draws it. Arg: class path; none = the test box (Tool slot)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&GiveItem));
}

UKochInventoryComponent::UKochInventoryComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	Slots.SetNum(KochInventory::NumSlots);
}

void UKochInventoryComponent::BeginPlay()
{
	Super::BeginPlay();

	Slots.SetNum(KochInventory::NumSlots);
	Character = Cast<AShooterCharacter>(GetOwner());
	if (Character)
	{
		Stance = Character->FindComponentByClass<UKochStanceComponent>();
		GuitarCase = Character->FindComponentByClass<UKochGuitarCaseComponent>();
	}
}

void UKochInventoryComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TransitionTimer);
	}

	// guns destroy themselves with their owner; items are plain actors we spawned
	for (FKochInventorySlot& Slot : Slots)
	{
		if (IsValid(Slot.Item))
		{
			Slot.Item->Destroy();
		}
		Slot.Item = nullptr;
	}

	// the context belongs to the local player, not to this pawn: take it back, or every respawn adds another
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = InputSubsystem.Get(); Subsystem && MappingContext)
	{
		Subsystem->RemoveMappingContext(MappingContext);
	}
}

void UKochInventoryComponent::SetupInput(UEnhancedInputComponent* Input)
{
	if (!Input)
	{
		return;
	}

	// no assets assigned: default actions and keys, so the inventory works on any Blueprint child without setup
	static const FKey SlotKeys[KochInventory::NumKeySlots] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven };
	bool bDefaultActions = !NextAction || !PreviousAction || !FireModeAction || !ThrowFragAction || !ThrowFlashbangAction
		|| SlotActions.Num() < KochInventory::NumKeySlots;
	SlotActions.SetNum(KochInventory::NumKeySlots);
	for (int32 Index = 0; Index < KochInventory::NumKeySlots; ++Index)
	{
		if (!SlotActions[Index])
		{
			SlotActions[Index] = NewObject<UInputAction>(this, *FString::Printf(TEXT("IA_KochSlot%d"), Index + 1));
			bDefaultActions = true;
		}
	}
	if (!NextAction)
	{
		NextAction = NewObject<UInputAction>(this, TEXT("IA_KochNextItem"));
	}
	if (!PreviousAction)
	{
		PreviousAction = NewObject<UInputAction>(this, TEXT("IA_KochPreviousItem"));
	}
	if (!FireModeAction)
	{
		FireModeAction = NewObject<UInputAction>(this, TEXT("IA_KochFireMode"));
	}
	if (!ThrowFragAction)
	{
		ThrowFragAction = NewObject<UInputAction>(this, TEXT("IA_KochThrowFrag"));
	}
	if (!ThrowFlashbangAction)
	{
		ThrowFlashbangAction = NewObject<UInputAction>(this, TEXT("IA_KochThrowFlashbang"));
	}
	if (!MappingContext || bDefaultActions)
	{
		MappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_KochInventory"));
		MappingContext->MapKey(ThrowFragAction, EKeys::G);
		MappingContext->MapKey(ThrowFragAction, EKeys::Gamepad_DPad_Down);
		MappingContext->MapKey(ThrowFlashbangAction, EKeys::F);
		for (int32 Index = 0; Index < KochInventory::NumKeySlots; ++Index)
		{
			MappingContext->MapKey(SlotActions[Index], SlotKeys[Index]);
		}
		// wheel down = next, as in most shooters
		MappingContext->MapKey(NextAction, EKeys::MouseScrollDown);
		MappingContext->MapKey(NextAction, EKeys::Gamepad_DPad_Right);
		MappingContext->MapKey(PreviousAction, EKeys::MouseScrollUp);
		MappingContext->MapKey(PreviousAction, EKeys::Gamepad_DPad_Left);
		MappingContext->MapKey(FireModeAction, EKeys::B);
		MappingContext->MapKey(FireModeAction, EKeys::Gamepad_DPad_Up);
	}

	Input->BindAction(SlotActions[0], ETriggerEvent::Started, this, &UKochInventoryComponent::SelectSlot1);
	Input->BindAction(SlotActions[1], ETriggerEvent::Started, this, &UKochInventoryComponent::SelectSlot2);
	Input->BindAction(SlotActions[2], ETriggerEvent::Started, this, &UKochInventoryComponent::SelectSlot3);
	Input->BindAction(SlotActions[3], ETriggerEvent::Started, this, &UKochInventoryComponent::SelectSlot4);
	Input->BindAction(SlotActions[4], ETriggerEvent::Started, this, &UKochInventoryComponent::SelectSlot5);
	Input->BindAction(SlotActions[5], ETriggerEvent::Started, this, &UKochInventoryComponent::SelectSlot6);
	Input->BindAction(SlotActions[6], ETriggerEvent::Started, this, &UKochInventoryComponent::SelectSlot7);
	Input->BindAction(ThrowFragAction, ETriggerEvent::Started, this, &UKochInventoryComponent::ThrowFrag);
	Input->BindAction(ThrowFlashbangAction, ETriggerEvent::Started, this, &UKochInventoryComponent::ThrowFlashbang);
	Input->BindAction(NextAction, ETriggerEvent::Started, this, &UKochInventoryComponent::SelectNext);
	Input->BindAction(PreviousAction, ETriggerEvent::Started, this, &UKochInventoryComponent::SelectPrevious);
	Input->BindAction(FireModeAction, ETriggerEvent::Started, this, &UKochInventoryComponent::CycleFireMode);

	const APawn* Pawn = Cast<APawn>(GetOwner());
	const APlayerController* Player = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	const ULocalPlayer* LocalPlayer = Player ? Player->GetLocalPlayer() : nullptr;
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr)
	{
		Subsystem->AddMappingContext(MappingContext, MappingPriority);
		InputSubsystem = Subsystem;
	}
}

void UKochInventoryComponent::GrantStartingLoadout(TSubclassOf<AActor> ExtraClass)
{
	TArray<TSubclassOf<AActor>> Classes = StartingLoadout;
	if (ExtraClass)
	{
		Classes.Insert(ExtraClass, 0);
	}
	Frags = FMath::Min(StartingFrags, MaxThrowables);
	Flashbangs = FMath::Min(StartingFlashbangs, MaxThrowables);
	for (const TSubclassOf<AActor>& Class : Classes)
	{
		if (!Class)
		{
			continue;
		}
		if (Class->IsChildOf(AShooterWeapon::StaticClass()))
		{
			AddWeapon(TSubclassOf<AShooterWeapon>(Class.Get()), false);
		}
		else
		{
			AddItem(Class, false);
		}
	}

	// story start: the rifle travels in the guitar case
	bPrimaryInCase = bPrimaryStartsInCase && GuitarCase && Slots[static_cast<int32>(EKochItemSlot::Primary)].Weapon;
}

EKochItemSlot UKochInventoryComponent::SlotForWeapon(const AShooterWeapon* Weapon) const
{
	if (const UKochWeaponData* Data = Weapon ? Weapon->GetWeaponData() : nullptr)
	{
		return Data->Slot;
	}
	// template guns without data: primary first, then the sidearm slot
	return Slots[static_cast<int32>(EKochItemSlot::Primary)].IsEmpty() ? EKochItemSlot::Primary : EKochItemSlot::Sidearm;
}

AShooterWeapon* UKochInventoryComponent::AddWeapon(TSubclassOf<AShooterWeapon> WeaponClass, bool bSelect)
{
	UWorld* World = GetWorld();
	if (!WeaponClass || !Character || !World)
	{
		return nullptr;
	}

	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		if (Slots[Index].Weapon && Slots[Index].Weapon->IsA(WeaponClass))
		{
			if (bSelect)
			{
				SelectSlot(static_cast<EKochItemSlot>(Index));
			}
			return Slots[Index].Weapon;
		}
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = Character;
	SpawnParams.Instigator = Character;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParams.TransformScaleMethod = ESpawnActorScaleMethod::MultiplyWithRoot;
	AShooterWeapon* Weapon = World->SpawnActor<AShooterWeapon>(WeaponClass, Character->GetActorTransform(), SpawnParams);
	if (!Weapon)
	{
		return nullptr;
	}

	// spawned attached and visible: put away until drawn
	Weapon->SetActorHiddenInGame(true);

	const int32 Index = static_cast<int32>(SlotForWeapon(Weapon));
	if (Index == ActiveIndex && State != EKochHandsState::Empty)
	{
		// replacing what is in hand: drop it at once, the new one comes up below
		EmptyHandsAtOnce();
	}
	ClearSlot(Index);
	Slots[Index].Weapon = Weapon;
	OnInventoryChanged.Broadcast();

	if (bSelect)
	{
		SelectSlot(static_cast<EKochItemSlot>(Index));
	}
	return Weapon;
}

AActor* UKochInventoryComponent::AddItem(TSubclassOf<AActor> ItemClass, bool bSelect)
{
	UWorld* World = GetWorld();
	if (!ItemClass || !Character || !World)
	{
		return nullptr;
	}
	if (!ItemClass->ImplementsInterface(UKochEquippable::StaticClass()))
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Inventory: %s is not an IKochEquippable item"), *ItemClass->GetName());
		return nullptr;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = Character;
	SpawnParams.Instigator = Character;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Item = World->SpawnActor<AActor>(ItemClass, Character->GetActorTransform(), SpawnParams);
	IKochEquippable* Equippable = GetEquippable(Item);
	if (!Equippable)
	{
		return nullptr;
	}
	Item->SetActorHiddenInGame(true);

	const int32 Index = static_cast<int32>(Equippable->GetItemSlot());
	if (Index == ActiveIndex && State != EKochHandsState::Empty)
	{
		EmptyHandsAtOnce();
	}
	ClearSlot(Index);
	Slots[Index].Item = Item;
	OnInventoryChanged.Broadcast();

	if (bSelect)
	{
		SelectSlot(static_cast<EKochItemSlot>(Index));
	}
	return Item;
}

void UKochInventoryComponent::ClearSlot(int32 Index)
{
	FKochInventorySlot& Slot = Slots[Index];
	if (IsValid(Slot.Weapon))
	{
		Slot.Weapon->Destroy();
	}
	if (IsValid(Slot.Item))
	{
		Slot.Item->Destroy();
	}
	Slot = FKochInventorySlot();
	if (Index == static_cast<int32>(EKochItemSlot::Primary))
	{
		bPrimaryInCase = false;
	}
}

IKochEquippable* UKochInventoryComponent::GetEquippable(AActor* Item) const
{
	return Cast<IKochEquippable>(Item);
}

AShooterWeapon* UKochInventoryComponent::GetWeaponInSlot(EKochItemSlot Slot) const
{
	const int32 Index = static_cast<int32>(Slot);
	return Slots.IsValidIndex(Index) ? Slots[Index].Weapon.Get() : nullptr;
}

AShooterWeapon* UKochInventoryComponent::FindWeapon(TSubclassOf<AShooterWeapon> WeaponClass) const
{
	for (const FKochInventorySlot& Slot : Slots)
	{
		if (WeaponClass && Slot.Weapon && Slot.Weapon->IsA(WeaponClass))
		{
			return Slot.Weapon;
		}
	}
	return nullptr;
}

TSubclassOf<AShooterWeapon> UKochInventoryComponent::FindPickupVersion(const UClass* DroppedClass) const
{
	// the most specific mapped parent wins (BP_Rifle_AK_Guard -> its own entry if there is one, else BP_Rifle_AK's)
	TSubclassOf<AShooterWeapon> Best;
	const UClass* BestKey = nullptr;
	for (const TPair<TSubclassOf<AShooterWeapon>, TSubclassOf<AShooterWeapon>>& Pair : PickupVersions)
	{
		const UClass* Key = Pair.Key.Get();
		if (DroppedClass && Key && Pair.Value && DroppedClass->IsChildOf(Key) && (!BestKey || Key->IsChildOf(BestKey)))
		{
			BestKey = Key;
			Best = Pair.Value;
		}
	}
	return Best;
}

int32 UKochInventoryComponent::AddThrowables(bool bFlashbang, int32 Count)
{
	int32& Carried = bFlashbang ? Flashbangs : Frags;
	const int32 Taken = FMath::Clamp(MaxThrowables - Carried, 0, FMath::Max(Count, 0));
	Carried += Taken;
	if (Taken > 0)
	{
		OnInventoryChanged.Broadcast();
	}
	return Taken;
}

bool UKochInventoryComponent::Throw(bool bFlashbang)
{
	const int32 Carried = bFlashbang ? Flashbangs : Frags;
	UWorld* World = GetWorld();
	if (!GetThrowableClass(bFlashbang) || (!bUnlimitedThrowables && Carried <= 0) || !World || !Character || Character->IsDead()
		|| GetThrowTime() >= 0.0f || World->GetTimeSeconds() - LastThrowTime < ThrowCooldown)
	{
		return false;
	}

	bThrowFlashbang = bFlashbang;
	ThrowStartTime = World->GetTimeSeconds();
	LastThrowTime = ThrowStartTime;
	World->GetTimerManager().SetTimer(ThrowTimer, this, &UKochInventoryComponent::ReleaseThrow, ThrowWindup, false);
	if (ThrowSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, ThrowSound, Character->GetPawnViewLocation());
	}

	// the gun hand dips while the other hand throws
	if (UKochViewMotionComponent* ViewMotion = Character->FindComponentByClass<UKochViewMotionComponent>())
	{
		ViewMotion->AddHandlingJolt(FVector(0.0, 2.0, -4.0));
	}
	return true;
}

float UKochInventoryComponent::GetThrowTime() const
{
	const UWorld* World = GetWorld();
	const double Since = World ? World->GetTimeSeconds() - ThrowStartTime : -1.0;
	return Since >= 0.0 && Since <= ThrowWindup + ThrowRecover ? static_cast<float>(Since) : -1.0f;
}

void UKochInventoryComponent::ReleaseThrow()
{
	const TSubclassOf<AKochThrowable> Class = GetThrowableClass(bThrowFlashbang);
	UWorld* World = GetWorld();
	const APlayerController* Player = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
	if (!Class || !World || !Player || Character->IsDead())
	{
		return;
	}

	// leaves the throwing hand (where the first-person arms let go), along the view, with the body's own speed added
	FVector Eyes;
	FRotator View;
	Player->GetPlayerViewPoint(Eyes, View);
	FVector Start = Eyes + View.RotateVector(ThrowReleaseOffset);

	// face against a wall: release at the eyes instead of inside the wall
	FHitResult Blocked;
	if (World->LineTraceSingleByChannel(Blocked, Eyes, Start, ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(KochThrowStart), false, Character)))
	{
		Start = Eyes;
	}

	FActorSpawnParameters Params;
	Params.Owner = Character;
	Params.Instigator = Character;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AKochThrowable* Thrown = World->SpawnActor<AKochThrowable>(Class, Start, View, Params);
	if (!Thrown)
	{
		return;
	}
	Thrown->Launch(View.Vector() * ThrowSpeed + FVector(0.0, 0.0, ThrowLift) + Character->GetVelocity());

	if (!bUnlimitedThrowables)
	{
		int32& Carried = bThrowFlashbang ? Flashbangs : Frags;
		Carried = FMath::Max(Carried - 1, 0);
	}
	OnInventoryChanged.Broadcast();
}

AShooterWeapon* UKochInventoryComponent::GetHeldWeapon() const
{
	return (State != EKochHandsState::Empty && Slots.IsValidIndex(ActiveIndex)) ? Slots[ActiveIndex].Weapon.Get() : nullptr;
}

AActor* UKochInventoryComponent::GetHeldItem() const
{
	return (State != EKochHandsState::Empty && Slots.IsValidIndex(ActiveIndex)) ? Slots[ActiveIndex].Item.Get() : nullptr;
}

void UKochInventoryComponent::SetState(EKochHandsState NewState)
{
	State = NewState;

	// aiming down sights needs a gun up and ready
	if (Stance)
	{
		Stance->SetWeaponReady(State == EKochHandsState::Ready && GetHeldWeapon() != nullptr);
	}
	OnInventoryChanged.Broadcast();
}

void UKochInventoryComponent::SelectSlot(EKochItemSlot Slot)
{
	const int32 Index = static_cast<int32>(Slot);
	if (!Character || Character->IsDead() || !Slots.IsValidIndex(Index) || Slots[Index].IsEmpty())
	{
		return;
	}

	switch (State)
	{
	case EKochHandsState::Empty:
		StartDraw(Index);
		break;

	case EKochHandsState::Ready:
		if (Index != ActiveIndex)
		{
			PendingIndex = Index;
			StartHolster(false);
		}
		break;

	case EKochHandsState::Drawing:
		// the same slot again cancels a queued change; another one waits for the draw to finish
		PendingIndex = Index == ActiveIndex ? INDEX_NONE : Index;
		bHolsterAfterDraw = false;
		break;

	case EKochHandsState::Holstering:
		PendingIndex = Index;
		break;
	}
}

void UKochInventoryComponent::SelectAdjacent(int32 Direction)
{
	// step from where the hands are going, so fast wheel flicks walk through the slots
	const int32 Step = Direction >= 0 ? 1 : -1;
	int32 From = PendingIndex != INDEX_NONE ? PendingIndex : (ActiveIndex != INDEX_NONE ? ActiveIndex : LastIndex);
	// nothing held yet: start just before the first (or after the last) slot and look at all of them
	const bool bFromNothing = From == INDEX_NONE;
	if (bFromNothing)
	{
		From = Step > 0 ? KochInventory::NumSlots - 1 : 0;
	}
	for (int32 Offset = 1; Offset < KochInventory::NumSlots + (bFromNothing ? 1 : 0); ++Offset)
	{
		const int32 Index = (From + Step * Offset + KochInventory::NumSlots) % KochInventory::NumSlots;
		if (!Slots[Index].IsEmpty())
		{
			SelectSlot(static_cast<EKochItemSlot>(Index));
			return;
		}
	}
}

void UKochInventoryComponent::ToggleHolster()
{
	if (!Character || Character->IsDead())
	{
		return;
	}

	switch (State)
	{
	case EKochHandsState::Empty:
	{
		// draw what was held last, else the first filled slot (the rifle from the case)
		int32 Index = Slots.IsValidIndex(LastIndex) && !Slots[LastIndex].IsEmpty() ? LastIndex : INDEX_NONE;
		for (int32 Candidate = 0; Index == INDEX_NONE && Candidate < Slots.Num(); ++Candidate)
		{
			Index = Slots[Candidate].IsEmpty() ? INDEX_NONE : Candidate;
		}
		if (Index != INDEX_NONE)
		{
			StartDraw(Index);
		}
		break;
	}

	case EKochHandsState::Ready:
		PendingIndex = INDEX_NONE;
		StartHolster(ActiveIndex == static_cast<int32>(EKochItemSlot::Primary));
		break;

	case EKochHandsState::Drawing:
		PendingIndex = INDEX_NONE;
		bHolsterAfterDraw = true;
		break;

	case EKochHandsState::Holstering:
		// already going away: just forget a queued switch
		PendingIndex = INDEX_NONE;
		break;
	}
}

void UKochInventoryComponent::StartDraw(int32 Index)
{
	ActiveIndex = Index;
	LastIndex = Index;
	PendingIndex = INDEX_NONE;
	bHolsterAfterDraw = false;
	SetState(EKochHandsState::Drawing);

	// from the case: swing it round and unzip first, then the rifle comes up
	if (Index == static_cast<int32>(EKochItemSlot::Primary) && bPrimaryInCase && GuitarCase)
	{
		GuitarCase->PlayOpen();
		GetWorld()->GetTimerManager().SetTimer(TransitionTimer, this, &UKochInventoryComponent::RaiseActive, FMath::Max(GuitarCase->GetOpenTime(), 0.01f), false);
		return;
	}
	RaiseActive();
}

void UKochInventoryComponent::RaiseActive()
{
	if (!Slots.IsValidIndex(ActiveIndex))
	{
		SetState(EKochHandsState::Empty);
		return;
	}

	float RaiseTime = 0.0f;
	FKochInventorySlot& Slot = Slots[ActiveIndex];
	// out of the opened guitar case: the case's own pull (UKochTrueFirstPersonComponent shows it on the same clock)
	const bool bFromCase = ActiveIndex == static_cast<int32>(EKochItemSlot::Primary) && bPrimaryInCase && GuitarCase;
	if (Slot.Weapon)
	{
		if (ActiveIndex == static_cast<int32>(EKochItemSlot::Primary))
		{
			bPrimaryInCase = false;
		}
		Slot.Weapon->ActivateWeapon(KochInventory::PlayerNoiseTag);
		if (const UKochWeaponData* Data = Slot.Weapon->GetWeaponData())
		{
			PlayMontage(DrawMontageFor(Data), 1.0f);
			Slot.Weapon->PlayHandlingSound(Data->Sounds.Draw);
		}
		RaiseTime = Slot.Weapon->GetDrawTime();
		if (bFromCase)
		{
			GuitarCase->PlayPull();
			RaiseTime = GuitarCase->GetPullTime();
		}
	}
	else if (IKochEquippable* Equippable = GetEquippable(Slot.Item))
	{
		Slot.Item->SetActorHiddenInGame(false);
		Equippable->OnEquipped(Character);
		RaiseTime = Equippable->GetEquipTime();
	}

	if (RaiseTime > 0.0f)
	{
		GetWorld()->GetTimerManager().SetTimer(TransitionTimer, this, &UKochInventoryComponent::FinishDraw, RaiseTime, false);
	}
	else
	{
		FinishDraw();
	}
}

void UKochInventoryComponent::FinishDraw()
{
	SetState(EKochHandsState::Ready);

	if (bHolsterAfterDraw)
	{
		bHolsterAfterDraw = false;
		StartHolster(ActiveIndex == static_cast<int32>(EKochItemSlot::Primary));
		return;
	}
	if (PendingIndex != INDEX_NONE)
	{
		StartHolster(false);
		return;
	}

	// the trigger was pulled during the draw and is still held: the gun fires as soon as it is up
	if (bUseHeld)
	{
		StartUse();
	}
}

void UKochInventoryComponent::StartHolster(bool bPackIntoCase)
{
	if (!Slots.IsValidIndex(ActiveIndex))
	{
		SetState(EKochHandsState::Empty);
		return;
	}

	bPacking = bPackIntoCase && GuitarCase && ActiveIndex == static_cast<int32>(EKochItemSlot::Primary);
	SetState(EKochHandsState::Holstering);

	float HolsterTime = ItemHolsterTime;
	FKochInventorySlot& Slot = Slots[ActiveIndex];
	if (Slot.Weapon)
	{
		Slot.Weapon->StopFiring();
		if (const UKochWeaponData* Data = Slot.Weapon->GetWeaponData())
		{
			// no holster clip: the draw clip backwards
			if (Data->HolsterMontage)
			{
				PlayMontage(Data->HolsterMontage, 1.0f);
			}
			else
			{
				PlayMontage(DrawMontageFor(Data), -1.0f);
			}
			Slot.Weapon->PlayHandlingSound(Data->Sounds.Holster);
		}
		HolsterTime = Slot.Weapon->GetHolsterTime();
		// back into the guitar case: the case's own stow (UKochTrueFirstPersonComponent shows it on the same clock)
		if (bPacking)
		{
			GuitarCase->PlayStow();
			HolsterTime = GuitarCase->GetStowTime();
		}
	}
	else if (IKochEquippable* Equippable = GetEquippable(Slot.Item))
	{
		Equippable->StopPrimaryUse();
	}

	if (HolsterTime > 0.0f)
	{
		GetWorld()->GetTimerManager().SetTimer(TransitionTimer, this, &UKochInventoryComponent::FinishHolster, HolsterTime, false);
	}
	else
	{
		FinishHolster();
	}
}

void UKochInventoryComponent::FinishHolster()
{
	if (Slots.IsValidIndex(ActiveIndex))
	{
		FKochInventorySlot& Slot = Slots[ActiveIndex];
		if (Slot.Weapon)
		{
			Slot.Weapon->DeactivateWeapon();
		}
		else if (IKochEquippable* Equippable = GetEquippable(Slot.Item))
		{
			Equippable->OnUnequipped();
			Slot.Item->SetActorHiddenInGame(true);
		}
	}

	// into the case: the hands stay busy while it is zipped shut
	if (bPacking && GuitarCase)
	{
		bPacking = false;
		bPrimaryInCase = true;
		GuitarCase->PlayClose();
		GetWorld()->GetTimerManager().SetTimer(TransitionTimer, this, &UKochInventoryComponent::FinishPack, FMath::Max(GuitarCase->GetCloseTime(), 0.01f), false);
		return;
	}
	FinishPack();
}

void UKochInventoryComponent::FinishPack()
{
	bPacking = false;
	ActiveIndex = INDEX_NONE;
	SetState(EKochHandsState::Empty);
	RunPending();
}

void UKochInventoryComponent::RunPending()
{
	const int32 Index = PendingIndex;
	PendingIndex = INDEX_NONE;
	if (Slots.IsValidIndex(Index) && !Slots[Index].IsEmpty())
	{
		StartDraw(Index);
	}
}

void UKochInventoryComponent::StartUse()
{
	bUseHeld = true;
	if (State != EKochHandsState::Ready || !Slots.IsValidIndex(ActiveIndex) || (Character && Character->IsDead()))
	{
		return;
	}

	FKochInventorySlot& Slot = Slots[ActiveIndex];
	if (Slot.Weapon)
	{
		Slot.Weapon->StartFiring();
	}
	else if (IKochEquippable* Equippable = GetEquippable(Slot.Item))
	{
		Equippable->StartPrimaryUse();
	}
}

void UKochInventoryComponent::StopUse()
{
	bUseHeld = false;
	if (State == EKochHandsState::Empty || !Slots.IsValidIndex(ActiveIndex))
	{
		return;
	}

	FKochInventorySlot& Slot = Slots[ActiveIndex];
	if (Slot.Weapon)
	{
		Slot.Weapon->StopFiring();
	}
	else if (IKochEquippable* Equippable = GetEquippable(Slot.Item))
	{
		Equippable->StopPrimaryUse();
	}
}

void UKochInventoryComponent::Reload()
{
	if (AShooterWeapon* Weapon = State == EKochHandsState::Ready ? GetHeldWeapon() : nullptr)
	{
		Weapon->StartReload();
	}
}

void UKochInventoryComponent::CycleFireMode()
{
	if (AShooterWeapon* Weapon = State == EKochHandsState::Ready ? GetHeldWeapon() : nullptr)
	{
		Weapon->CycleFireMode();
	}
}

void UKochInventoryComponent::HandleOwnerDeath()
{
	EmptyHandsAtOnce();
}

void UKochInventoryComponent::EmptyHandsAtOnce()
{
	GetWorld()->GetTimerManager().ClearTimer(TransitionTimer);
	bUseHeld = false;
	bPacking = false;
	bHolsterAfterDraw = false;
	PendingIndex = INDEX_NONE;

	if (State != EKochHandsState::Empty && Slots.IsValidIndex(ActiveIndex))
	{
		FKochInventorySlot& Slot = Slots[ActiveIndex];
		if (Slot.Weapon)
		{
			Slot.Weapon->DeactivateWeapon();
		}
		else if (IKochEquippable* Equippable = GetEquippable(Slot.Item))
		{
			Equippable->StopPrimaryUse();
			Equippable->OnUnequipped();
			Slot.Item->SetActorHiddenInGame(true);
		}
	}
	ActiveIndex = INDEX_NONE;
	SetState(EKochHandsState::Empty);
}

UAnimMontage* UKochInventoryComponent::DrawMontageFor(const UKochWeaponData* Data) const
{
	if (!Data)
	{
		return nullptr;
	}
	return (Character && Character->GetFirstPersonBody() && Data->BodyDrawMontage) ? Data->BodyDrawMontage.Get() : Data->DrawMontage.Get();
}

void UKochInventoryComponent::PlayMontage(UAnimMontage* Montage, float Rate) const
{
	if (!Montage || !Character)
	{
		return;
	}

	// backwards: start at the end; the montage runs to its start and blends out there
	const float StartAt = Rate < 0.0f ? Montage->GetPlayLength() : 0.0f;
	for (USkeletalMeshComponent* Mesh : { Character->GetFirstPersonMesh(), Character->GetMesh() })
	{
		if (UAnimInstance* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr)
		{
			Anim->Montage_Play(Montage, Rate, EMontagePlayReturnType::MontageLength, StartAt);
		}
	}
}
