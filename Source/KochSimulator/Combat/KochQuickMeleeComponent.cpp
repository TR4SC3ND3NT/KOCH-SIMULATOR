// See KochQuickMeleeComponent.h.

#include "Combat/KochQuickMeleeComponent.h"
#include "Combat/KochFinishPromptWidget.h"
#include "Combat/KochKnife.h"
#include "Components/InputComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Misc/PackageName.h"
#include "ShooterCharacter.h"
#include "ShooterWeapon.h"
#include "TimerManager.h"
#include "Weapons/KochInventoryComponent.h"

#define LOCTEXT_NAMESPACE "KochQuickMelee"

namespace
{
	const TCHAR* QuickMeleeKnifePath = TEXT("/Game/KochSimulator/Combat/Items/BP_KochKnife.BP_KochKnife_C");

	/** Above the inventory's context (0); V is not bound anywhere else. */
	constexpr int32 QuickMeleeMappingPriority = 2;

	/** Seconds between checks whether the quick knife has finished. */
	constexpr float QuickMeleeCheckInterval = 0.05f;
}

UKochQuickMeleeComponent::UKochQuickMeleeComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	KnifeClass = TSoftClassPtr<AKochKnife>(FSoftObjectPath(QuickMeleeKnifePath));
}

void UKochQuickMeleeComponent::BeginPlay()
{
	Super::BeginPlay();

	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn)
	{
		return;
	}
	// possession usually comes after BeginPlay: set up when the local player takes this pawn
	Pawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &UKochQuickMeleeComponent::HandleControllerChanged);
	SetupForPlayer();
}

void UKochQuickMeleeComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	TearDown();
	Super::EndPlay(EndPlayReason);
}

void UKochQuickMeleeComponent::HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	const APlayerController* Player = Cast<APlayerController>(NewController);
	if (Player && Player->IsLocalController())
	{
		SetupForPlayer();
	}
	else
	{
		TearDown();
	}
}

void UKochQuickMeleeComponent::SetupForPlayer()
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* Player = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (bSetUp || !Player || !Player->IsLocalController())
	{
		return;
	}
	bSetUp = true;

	// input: own action and context with the default keys unless assets are assigned
	if (!MeleeAction)
	{
		MeleeAction = NewObject<UInputAction>(this, TEXT("IA_KochQuickMelee"));
	}
	if (!MappingContext)
	{
		MappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_KochQuickMelee"));
		// F throws the flashbang (inventory): melee is V, or the mouse thumb button
		MappingContext->MapKey(MeleeAction, EKeys::V);
		MappingContext->MapKey(MeleeAction, EKeys::ThumbMouseButton);
		MappingContext->MapKey(MeleeAction, EKeys::Gamepad_RightThumbstick);
	}
	if (const ULocalPlayer* Local = Player->GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = Local->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			Subsystem->AddMappingContext(MappingContext, QuickMeleeMappingPriority);
		}
	}
	MeleeInput = NewObject<UEnhancedInputComponent>(Pawn, TEXT("KochQuickMeleeInput"));
	MeleeInput->RegisterComponent();
	MeleeInput->BindAction(MeleeAction, ETriggerEvent::Started, this, &UKochQuickMeleeComponent::QuickMelee);
	Player->PushInputComponent(MeleeInput);

	// Owned by the controller and never registered: APlayerController::BuildInputStack adds every input component
	// found on the pawn, so a blocking one there would swallow all player input, not only during takedowns.
	BlockerInput = NewObject<UInputComponent>(Player, TEXT("KochQuickMeleeBlocker"));
	BlockerInput->bBlockInput = true;

	// the quick knife: spawned once, kept out of sight until the key is pressed
	UClass* Class = KnifeClass.Get();
	if (!Class && !KnifeClass.IsNull() && FPackageName::DoesPackageExist(KnifeClass.ToSoftObjectPath().GetLongPackageName()))
	{
		Class = KnifeClass.LoadSynchronous();
	}
	FActorSpawnParameters Params;
	Params.Owner = Pawn;
	Params.Instigator = Pawn;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	QuickKnife = GetWorld()->SpawnActor<AKochKnife>(Class ? Class : AKochKnife::StaticClass(), Pawn->GetActorTransform(), Params);

	Prompt = CreateWidget<UKochFinishPromptWidget>(Player, UKochFinishPromptWidget::StaticClass());
	if (Prompt)
	{
		Prompt->AddToViewport(4);
		Prompt->SetPrompt(FText::GetEmpty());
	}

	GetWorld()->GetTimerManager().SetTimer(PromptTimer, this, &UKochQuickMeleeComponent::UpdatePrompt, PromptInterval, true);
}

void UKochQuickMeleeComponent::TearDown()
{
	if (!bSetUp)
	{
		return;
	}
	bSetUp = false;

	if (bBusy)
	{
		EndQuickMelee();
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PromptTimer);
		World->GetTimerManager().ClearTimer(FinishTimer);
	}
	if (Prompt)
	{
		Prompt->RemoveFromParent();
		Prompt = nullptr;
	}

	const APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* Player = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (Player)
	{
		Player->PopInputComponent(MeleeInput);
		Player->PopInputComponent(BlockerInput);
		if (const ULocalPlayer* Local = Player->GetLocalPlayer())
		{
			if (UEnhancedInputLocalPlayerSubsystem* Subsystem = Local->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			{
				Subsystem->RemoveMappingContext(MappingContext);
			}
		}
	}
	if (MeleeInput)
	{
		MeleeInput->DestroyComponent();
		MeleeInput = nullptr;
	}
	if (BlockerInput)
	{
		BlockerInput->DestroyComponent();
		BlockerInput = nullptr;
	}
	if (QuickKnife)
	{
		QuickKnife->Destroy();
		QuickKnife = nullptr;
	}
}

AKochKnife* UKochQuickMeleeComponent::GetHeldKnife() const
{
	const UKochInventoryComponent* Inventory = GetOwner()->FindComponentByClass<UKochInventoryComponent>();
	if (!Inventory || Inventory->GetHandsState() != EKochHandsState::Ready)
	{
		return nullptr;
	}
	return Cast<AKochKnife>(Inventory->GetHeldItem());
}

void UKochQuickMeleeComponent::QuickMelee()
{
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	const AShooterCharacter* Shooter = Cast<AShooterCharacter>(Character);
	if (bBusy || !Character || (Shooter && Shooter->IsDead()))
	{
		return;
	}

	// the knife is already in hand: the key is just another way to use it
	if (AKochKnife* Held = GetHeldKnife())
	{
		Held->StartPrimaryUse();
		return;
	}
	if (!QuickKnife)
	{
		return;
	}

	SetGunLowered(true);
	QuickKnife->OnEquipped(Character);
	QuickKnife->SnapIntoView();
	QuickKnife->StartPrimaryUse();
	QuickKnife->StopPrimaryUse();

	bBusy = true;
	if (Prompt)
	{
		Prompt->SetPrompt(FText::GetEmpty());
	}
	CheckFinished();
	if (bBusy)
	{
		GetWorld()->GetTimerManager().SetTimer(FinishTimer, this, &UKochQuickMeleeComponent::CheckFinished, QuickMeleeCheckInterval, true);
	}
}

void UKochQuickMeleeComponent::CheckFinished()
{
	if (!QuickKnife || !QuickKnife->IsBusy())
	{
		EndQuickMelee();
		return;
	}

	APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* Player = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (QuickKnife->IsInTakedown() && Player && BlockerInput && !Player->IsInputComponentInStack(BlockerInput))
	{
		// a takedown owns the player for a second: no shots, steps or looking around underneath it
		Player->PushInputComponent(BlockerInput);
	}
}

void UKochQuickMeleeComponent::EndQuickMelee()
{
	GetWorld()->GetTimerManager().ClearTimer(FinishTimer);
	if (QuickKnife)
	{
		QuickKnife->OnUnequipped();
	}
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (APlayerController* Player = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr)
	{
		Player->PopInputComponent(BlockerInput);
	}
	SetGunLowered(false);
	bBusy = false;
}

void UKochQuickMeleeComponent::SetGunLowered(bool bLowered)
{
	UKochInventoryComponent* Inventory = GetOwner()->FindComponentByClass<UKochInventoryComponent>();
	AShooterWeapon* Gun = Inventory ? Inventory->GetHeldWeapon() : nullptr;
	if (bLowered)
	{
		if (Inventory)
		{
			Inventory->StopUse();
		}
		if (Gun && Gun->GetFirstPersonMesh())
		{
			Gun->GetFirstPersonMesh()->SetHiddenInGame(true, true);
			LoweredGun = Gun;
		}
		return;
	}

	// back only if it is still the gun in hand (a slot switch meanwhile hid or replaced it)
	AShooterWeapon* Lowered = Cast<AShooterWeapon>(LoweredGun.Get());
	if (Lowered && Lowered == Gun && Lowered->GetFirstPersonMesh())
	{
		Lowered->GetFirstPersonMesh()->SetHiddenInGame(false, true);
	}
	LoweredGun = nullptr;
}

void UKochQuickMeleeComponent::UpdatePrompt()
{
	if (!Prompt)
	{
		return;
	}
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	const AKochKnife* Knife = GetHeldKnife();
	if (!Knife)
	{
		Knife = QuickKnife;
	}
	if (bBusy || !Character || !Knife || (Knife != QuickKnife && Knife->IsBusy()))
	{
		Prompt->SetPrompt(FText::GetEmpty());
		return;
	}

	switch (Knife->PeekTakedown(*Character))
	{
	case EKochTakedownKind::Finish:
		Prompt->SetPrompt(LOCTEXT("Finish", "[V] Finish"));
		break;
	case EKochTakedownKind::Takedown:
		Prompt->SetPrompt(LOCTEXT("Takedown", "[V] Takedown"));
		break;
	default:
		Prompt->SetPrompt(FText::GetEmpty());
		break;
	}
}

#undef LOCTEXT_NAMESPACE
