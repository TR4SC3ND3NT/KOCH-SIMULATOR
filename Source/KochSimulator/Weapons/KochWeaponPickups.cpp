// See KochWeaponPickups.h.

#include "Weapons/KochWeaponPickups.h"
#include "Weapons/KochInventoryComponent.h"
#include "Weapons/KochWeaponData.h"
#include "ShooterCharacter.h"
#include "ShooterWeapon.h"
#include "KochInteractionSubsystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

#define LOCTEXT_NAMESPACE "KochWeaponPickups"

namespace KochPickups
{
	const FString PromptPrefix(TEXT("Prompt:"));
}

bool UKochWeaponPickupSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochWeaponPickupSubsystem::Deinitialize()
{
	if (UKochInventoryComponent* Inventory = BoundInventory.Get())
	{
		Inventory->OnInventoryChanged.Remove(InventoryHandle);
	}
	if (UKochInteractionSubsystem* Interaction = UKochInteractionSubsystem::Get(this))
	{
		Interaction->OnInteract.Remove(InteractHandle);
	}
	Super::Deinitialize();
}

void UKochWeaponPickupSubsystem::RegisterDrop(AShooterWeapon* Gun)
{
	if (!Gun)
	{
		return;
	}
	if (!InteractHandle.IsValid())
	{
		if (UKochInteractionSubsystem* Interaction = UKochInteractionSubsystem::Get(this))
		{
			InteractHandle = Interaction->OnInteract.AddUObject(this, &UKochWeaponPickupSubsystem::HandleInteract);
		}
	}

	Drops.RemoveAll([](const TWeakObjectPtr<AShooterWeapon>& Drop) { return !Drop.IsValid(); });
	Drops.AddUnique(Gun);
	while (Drops.Num() > MaxDrops)
	{
		SetPromptTag(Drops[0].Get(), FText::GetEmpty());
		Drops.RemoveAt(0);
	}
	RefreshPrompts();
}

UKochInventoryComponent* UKochWeaponPickupSubsystem::GetPlayerInventory()
{
	const AShooterCharacter* Player = Cast<AShooterCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	UKochInventoryComponent* Inventory = Player ? Player->GetInventory() : nullptr;
	if (Inventory != BoundInventory.Get())
	{
		if (UKochInventoryComponent* Old = BoundInventory.Get())
		{
			Old->OnInventoryChanged.Remove(InventoryHandle);
		}
		InventoryHandle.Reset();
		if (Inventory)
		{
			InventoryHandle = Inventory->OnInventoryChanged.AddUObject(this, &UKochWeaponPickupSubsystem::RefreshPrompts);
		}
		BoundInventory = Inventory;
	}
	return Inventory;
}

FText UKochWeaponPickupSubsystem::PromptFor(const AShooterWeapon* Gun, const UKochInventoryComponent* Inventory) const
{
	if (!Gun || !Gun->IsDropped() || !Inventory)
	{
		return FText::GetEmpty();
	}
	const TSubclassOf<AShooterWeapon> Version = Inventory->FindPickupVersion(Gun->GetClass());
	if (!Version)
	{
		return FText::GetEmpty();
	}
	const UKochWeaponData* Data = GetDefault<AShooterWeapon>(Version)->GetWeaponData();
	const FText Name = Data && !Data->DisplayName.IsEmpty() ? Data->DisplayName : FText::FromString(Version->GetName());

	if (const AShooterWeapon* Owned = Inventory->FindWeapon(Version))
	{
		// already carried: only its rounds, and only while there is room for them
		if (!Owned->HasLimitedReserve() || Owned->GetReserveAmmo() >= Data->MaxReserve)
		{
			return FText::GetEmpty();
		}
		return FText::Format(LOCTEXT("TakeAmmo", "Take {0} ammo"), Name);
	}
	return FText::Format(LOCTEXT("TakeGun", "Take {0}"), Name);
}

void UKochWeaponPickupSubsystem::RefreshPrompts()
{
	const UKochInventoryComponent* Inventory = GetPlayerInventory();
	for (const TWeakObjectPtr<AShooterWeapon>& Drop : Drops)
	{
		if (AShooterWeapon* Gun = Drop.Get())
		{
			SetPromptTag(Gun, PromptFor(Gun, Inventory));
		}
	}
}

void UKochWeaponPickupSubsystem::SetPromptTag(AActor* Actor, const FText& Prompt)
{
	if (!Actor)
	{
		return;
	}
	// the gun is ours: any prompt tag on it is the one we wrote
	Actor->Tags.RemoveAll([](const FName& Tag) { return Tag.ToString().StartsWith(KochPickups::PromptPrefix); });
	if (!Prompt.IsEmpty())
	{
		Actor->Tags.Add(FName(KochPickups::PromptPrefix + Prompt.ToString()));
	}
}

void UKochWeaponPickupSubsystem::HandleInteract(AActor* Target, APawn* User)
{
	AShooterWeapon* Gun = Cast<AShooterWeapon>(Target);
	if (Gun && Drops.Contains(Gun))
	{
		TakeFrom(Gun, User);
	}
}

bool UKochWeaponPickupSubsystem::TakeFrom(AShooterWeapon* Gun, APawn* User)
{
	const AShooterCharacter* Player = Cast<AShooterCharacter>(User);
	UKochInventoryComponent* Inventory = Player ? Player->GetInventory() : nullptr;
	if (!Gun || !Inventory || Player->IsDead())
	{
		return false;
	}
	const TSubclassOf<AShooterWeapon> Version = Inventory->FindPickupVersion(Gun->GetClass());
	const UKochWeaponData* Data = Version ? GetDefault<AShooterWeapon>(Version)->GetWeaponData() : nullptr;
	if (!Data)
	{
		return false;
	}

	// what the body carried: the rounds left in the gun plus a spare magazine
	const int32 InGun = FMath::Clamp(Gun->GetBulletCount(), 0, Data->MagazineSize);
	const int32 Spare = SpareMagazines * Data->MagazineSize;

	AShooterWeapon* Taken = nullptr;
	if (AShooterWeapon* Owned = Inventory->FindWeapon(Version))
	{
		if (Owned->AddReserveAmmo(InGun + Spare) <= 0)
		{
			return false;
		}
		Taken = Owned;
	}
	else
	{
		Taken = Inventory->AddWeapon(Version, true);
		if (!Taken)
		{
			return false;
		}
		Taken->SetAmmo(InGun, Spare);

		// the gun on the floor is now in the hero's hands
		if (USkeletalMeshComponent* Mesh = Gun->GetThirdPersonMesh())
		{
			Mesh->SetSimulatePhysics(false);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetVisibility(false, true);
		}
	}
	Taken->PlayHandlingSound(Data->Sounds.AmmoPickup);

	// emptied either way: no longer a pickup
	Gun->SetAmmo(0, 0);
	Drops.Remove(Gun);
	SetPromptTag(Gun, FText::GetEmpty());
	RefreshPrompts();
	return true;
}

#undef LOCTEXT_NAMESPACE
