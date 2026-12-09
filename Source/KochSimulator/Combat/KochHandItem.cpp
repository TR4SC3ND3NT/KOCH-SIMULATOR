// See KochHandItem.h.

#include "Combat/KochHandItem.h"
#include "Combat/KochKnife.h"
#include "Combat/KochPepperSpray.h"
#include "Camera/CameraComponent.h"
#include "Components/InputComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "KochSimulator.h"
#include "KochSimulatorCharacter.h"
#include "ShooterCharacter.h"

namespace
{
	/** Blueprint children made by Scripts/Unreal/Combat/setup_kills.py (mesh, sounds, FX); the native class is the fallback. */
	const TCHAR* KnifeClassPath = TEXT("/Game/KochSimulator/Combat/Items/BP_KochKnife.BP_KochKnife_C");
	const TCHAR* SprayClassPath = TEXT("/Game/KochSimulator/Combat/Items/BP_KochPepperSpray.BP_KochPepperSpray_C");

	/** Tag of items spawned by the harness, so the next koch.Equip replaces them. */
	const FName HarnessItemTag("KochHarnessItem");

	FAutoConsoleCommandWithWorldAndArgs GKochEquipCommand(
		TEXT("koch.Equip"),
		TEXT("Test harness until the inventory lands: koch.Equip Knife | Spray | None. Holsters the gun; LMB uses the item."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AKochHandItem::HarnessEquip));
}

AKochHandItem::AKochHandItem()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	// after the camera has moved this frame, so the item never lags a frame behind the view
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	ViewRoot = CreateDefaultSubobject<USceneComponent>(TEXT("ViewRoot"));
	RootComponent = ViewRoot;

	ViewMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ViewMesh"));
	ViewMesh->SetupAttachment(ViewRoot);
	ViewMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ViewMesh->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
	ViewMesh->bOnlyOwnerSee = true;
	ViewMesh->CastShadow = false;
	ViewMesh->SetHiddenInGame(true);
}

void AKochHandItem::OnEquipped(ACharacter* NewHolder)
{
	if (!NewHolder)
	{
		return;
	}

	Holder = NewHolder;
	SetOwner(NewHolder);
	SetInstigator(NewHolder);

	const AKochSimulatorCharacter* KochCharacter = Cast<AKochSimulatorCharacter>(NewHolder);
	HolderCamera = KochCharacter ? KochCharacter->GetFirstPersonCameraComponent() : NewHolder->FindComponentByClass<UCameraComponent>();
	if (HolderCamera)
	{
		AttachToComponent(HolderCamera, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	}
	else
	{
		AttachToActor(NewHolder, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	}

	DrawAlpha = 0.0f;
	PoseLocation = FVector::ZeroVector;
	PoseRotation = FRotator::ZeroRotator;
	ViewMesh->SetHiddenInGame(false);
	SetActorTickEnabled(true);
}

void AKochHandItem::OnUnequipped()
{
	StopPrimaryUse();
	ViewMesh->SetHiddenInGame(true);
	SetActorTickEnabled(false);
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	Holder = nullptr;
	HolderCamera = nullptr;
}

void AKochHandItem::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsEquipped())
	{
		StopPrimaryUse();
	}
	Super::EndPlay(EndPlayReason);
}

void AKochHandItem::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!Holder.IsValid())
	{
		SetActorTickEnabled(false);
		return;
	}

	UpdatePose(DeltaSeconds);

	// rises from below the frame while drawn; a slow breathing drift keeps it alive at rest
	DrawAlpha = FMath::Min(1.0f, DrawAlpha + DeltaSeconds / EquipTime);
	const float Hidden = FMath::Square(1.0f - DrawAlpha);
	IdleTime += DeltaSeconds;
	const FVector Idle(0.0, FMath::Sin(IdleTime * 1.1f) * IdleSway, FMath::Sin(IdleTime * 2.2f) * IdleSway * 0.6f);
	const FVector DrawOffset(0.0, 0.0, -22.0 * Hidden);
	const FRotator DrawRotation(-35.0 * Hidden, 0.0, 15.0 * Hidden);

	const FTransform Pose((PoseRotation + DrawRotation).Quaternion(), PoseLocation + DrawOffset + Idle);
	ViewRoot->SetRelativeTransform(Pose * RestOffset);
}

void AKochHandItem::GetHolderView(FVector& OutLocation, FRotator& OutRotation) const
{
	if (HolderCamera)
	{
		OutLocation = HolderCamera->GetComponentLocation();
		OutRotation = HolderCamera->GetComponentRotation();
	}
	else if (const ACharacter* Character = Holder.Get())
	{
		Character->GetActorEyesViewPoint(OutLocation, OutRotation);
	}
	else
	{
		OutLocation = GetActorLocation();
		OutRotation = GetActorRotation();
	}
}

APlayerController* AKochHandItem::GetHolderPlayerController() const
{
	const ACharacter* Character = Holder.Get();
	return Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
}

void AKochHandItem::BindHarnessInput(APlayerController* Controller)
{
	if (!Controller || bHarnessInput)
	{
		return;
	}

	// pushed above the controller's own bindings, so LMB does not also drop a review mark
	EnableInput(Controller);
	if (InputComponent)
	{
		InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AKochHandItem::StartPrimaryUse);
		InputComponent->BindKey(EKeys::LeftMouseButton, IE_Released, this, &AKochHandItem::StopPrimaryUse);
		bHarnessInput = true;
	}
}

void AKochHandItem::HarnessEquip(const TArray<FString>& Args, UWorld* World)
{
	APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	ACharacter* Character = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
	if (!Character)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("koch.Equip: no player character"));
		return;
	}

	for (TActorIterator<AKochHandItem> It(World); It; ++It)
	{
		if (It->ActorHasTag(HarnessItemTag))
		{
			It->OnUnequipped();
			It->Destroy();
		}
	}

	const FString Which = Args.Num() > 0 ? Args[0] : FString();
	UClass* NativeClass = nullptr;
	const TCHAR* BlueprintPath = nullptr;
	if (Which.Equals(TEXT("Knife"), ESearchCase::IgnoreCase))
	{
		NativeClass = AKochKnife::StaticClass();
		BlueprintPath = KnifeClassPath;
	}
	else if (Which.Equals(TEXT("Spray"), ESearchCase::IgnoreCase))
	{
		NativeClass = AKochPepperSpray::StaticClass();
		BlueprintPath = SprayClassPath;
	}
	if (!NativeClass)
	{
		return; // "None" (or anything else): hands empty
	}

	UClass* ItemClass = LoadClass<AKochHandItem>(nullptr, BlueprintPath, nullptr, LOAD_Quiet | LOAD_NoWarn);
	if (!ItemClass)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("koch.Equip: %s missing (run setup_kills.py); using the bare native item"), BlueprintPath);
		ItemClass = NativeClass;
	}

	// the gun goes away first, or LMB would fire it too
	if (AShooterCharacter* Shooter = Cast<AShooterCharacter>(Character); Shooter && Shooter->HasWeaponDrawn())
	{
		Shooter->DoToggleWeapon();
	}

	FActorSpawnParameters Params;
	Params.Owner = Character;
	Params.Instigator = Character;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AKochHandItem* Item = World->SpawnActor<AKochHandItem>(ItemClass, Character->GetActorTransform(), Params);
	if (!Item)
	{
		return;
	}
	Item->Tags.Add(HarnessItemTag);
	Item->OnEquipped(Character);
	Item->BindHarnessInput(Controller);
}
