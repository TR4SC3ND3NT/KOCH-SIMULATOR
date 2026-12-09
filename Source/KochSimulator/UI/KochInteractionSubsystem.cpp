// See KochInteractionSubsystem.h.

#include "KochInteractionSubsystem.h"
#include "KochAwarenessComponent.h"
#include "KochEnemyCharacter.h"
#include "KochInteractionWidget.h"
#include "UI/KochInteractable.h"
#include "CollisionQueryParams.h"
#include "Camera/PlayerCameraManager.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	// TODO_LORE: placeholder lines until the guard dialogue (Ink) is written; see docs/lore/open_questions.md.
	const TCHAR* const StaffLines[] = {
		TEXT("Move along."),
		TEXT("Staff only past this point."),
		TEXT("Badge, please."),
		TEXT("Nothing to see here."),
	};
	const FName PromptTagPrefix(TEXT("Prompt:"));
}

// Same as pressing E (screenshot tool and testing).
static FAutoConsoleCommandWithWorld KochInteractCommand(
	TEXT("koch.Interact"), TEXT("Uses what the interaction prompt shows, like pressing E."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (UKochInteractionSubsystem* Interaction = UKochInteractionSubsystem::Get(World))
		{
			Interaction->Interact();
		}
	}));

bool UKochInteractionSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UKochInteractionSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UKochInteractionSubsystem, STATGROUP_Tickables);
}

UKochInteractionSubsystem* UKochInteractionSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UKochInteractionSubsystem>() : nullptr;
}

AActor* UKochInteractionSubsystem::FindTarget(FText& OutPrompt) const
{
	APlayerController* Controller = UGameplayStatics::GetPlayerController(this, 0);
	if (!Controller || !Controller->PlayerCameraManager || !Controller->GetPawn())
	{
		return nullptr;
	}
	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);

	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochInteract), false, Controller->GetPawn());
	if (!GetWorld()->SweepSingleByChannel(Hit, ViewLocation, ViewLocation + ViewRotation.Vector() * Reach, FQuat::Identity,
			ECC_Visibility, FCollisionShape::MakeSphere(18.0f), Params))
	{
		return nullptr;
	}
	AActor* Actor = Hit.GetActor();
	if (const AKochEnemyCharacter* Enemy = Cast<AKochEnemyCharacter>(Actor))
	{
		// passive staff only: a hostile enemy is not talked to
		if (Enemy->IsAlive() && Enemy->GetAwareness() && Enemy->GetAwareness()->TargetTag == FName("Staff"))
		{
			OutPrompt = FText::Format(NSLOCTEXT("KochInteraction", "Talk", "Talk to {0}"), Enemy->GetDisplayName());
			return Actor;
		}
		return nullptr;
	}
	if (const IKochInteractable* Usable = Cast<IKochInteractable>(Actor))
	{
		OutPrompt = Usable->GetInteractPrompt();
		return OutPrompt.IsEmpty() ? nullptr : Actor;
	}
	if (Actor)
	{
		for (const FName& Tag : Actor->Tags)
		{
			const FString Text = Tag.ToString();
			if (Text.StartsWith(PromptTagPrefix.ToString()))
			{
				OutPrompt = FText::FromString(Text.Mid(PromptTagPrefix.ToString().Len()));
				return Actor;
			}
		}
	}
	return nullptr;
}

void UKochInteractionSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	APlayerController* Controller = UGameplayStatics::GetPlayerController(this, 0);
	if (!Controller || !Controller->IsLocalController())
	{
		return;
	}
	if (!Widget)
	{
		Widget = CreateWidget<UKochInteractionWidget>(Controller, UKochInteractionWidget::StaticClass());
		if (Widget)
		{
			Widget->AddToPlayerScreen(2);
		}
	}
	FText Prompt;
	Target = FindTarget(Prompt);
	if (Widget)
	{
		Widget->SetPrompt(Prompt);
	}
}

void UKochInteractionSubsystem::Interact()
{
	FText Prompt;
	AActor* Actor = FindTarget(Prompt);
	if (!Actor || !Widget)
	{
		return;
	}
	if (const AKochEnemyCharacter* Enemy = Cast<AKochEnemyCharacter>(Actor))
	{
		const FText Line = FText::FromString(StaffLines[NextLine++ % UE_ARRAY_COUNT(StaffLines)]);
		Widget->ShowSpeech(Enemy->GetDisplayName(), Line, 3.0f);
	}
	else if (IKochInteractable* Usable = Cast<IKochInteractable>(Actor))
	{
		Usable->Interact(UGameplayStatics::GetPlayerController(this, 0));
	}
	// Actors with a "Prompt:" tag handle the key themselves (Blueprint or other code listens for the interaction later).
	OnInteract.Broadcast(Actor, UGameplayStatics::GetPlayerPawn(this, 0));
}
