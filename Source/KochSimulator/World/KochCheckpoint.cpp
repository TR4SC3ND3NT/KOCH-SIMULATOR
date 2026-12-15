// See KochCheckpoint.h.

#include "World/KochCheckpoint.h"
#include "World/KochCheckpointSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Save/KochSaveSubsystem.h"
#include "Components/ArrowComponent.h"
#include "Components/BoxComponent.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "CollisionQueryParams.h"

#define LOCTEXT_NAMESPACE "KochCheckpoint"

namespace
{
	const FName KochCheckpointPrologueEnd(TEXT("Prologue.End"));
}

FName AKochCheckpoint::GetSaveId() const
{
	return SaveId.IsNone() ? FName(*FString::Printf(TEXT("CP%d"), Order)) : SaveId;
}

FText AKochCheckpoint::GetCaption() const
{
	if (!Caption.IsEmpty())
	{
		return Caption;
	}
	// orders set by Scripts/Unreal/ai/setup_prologue_ai.py (1 gate, 2 inside the gate, 10 hall) and setup_campus_ai.py
	// (3 alley, 4 yard); plain place names only
	switch (Order)
	{
	case 1: return LOCTEXT("Gate", "Gate");
	case 2: return LOCTEXT("InsideGate", "Inside the gate");
	case 3: return LOCTEXT("Alley", "Alley");
	case 4: return LOCTEXT("Yard", "Yard");
	case 10: return LOCTEXT("Hall", "Block C hall");
	default: return FText::Format(LOCTEXT("Generic", "Checkpoint {0}"), FText::AsNumber(Order));
	}
}

bool AKochCheckpoint::ShouldSave() const
{
	return bSaveGame && bIsRespawnPoint && StoryEvent != KochCheckpointPrologueEnd;
}

void AKochCheckpoint::SettleAboveFloor(const FVector& Floor)
{
	bProjectToGround = false;
	SetActorLocation(Floor + FVector(0.0, 0.0, 100.0));
}

AKochCheckpoint::AKochCheckpoint()
{
	PrimaryActorTick.bCanEverTick = false;

	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	Trigger->InitBoxExtent(FVector(300.0, 300.0, 150.0));
	Trigger->SetCollisionProfileName(TEXT("Trigger"));
	Trigger->SetCanEverAffectNavigation(false);
	RootComponent = Trigger;

#if WITH_EDITORONLY_DATA
	Arrow = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("Arrow"));
	if (Arrow)
	{
		Arrow->SetupAttachment(Trigger);
		Arrow->ArrowSize = 2.0f;
	}
#endif
}

void AKochCheckpoint::BeginPlay()
{
	Super::BeginPlay();
	Trigger->OnComponentBeginOverlap.AddDynamic(this, &AKochCheckpoint::HandleOverlap);
	if (!RequiredEvent.IsNone())
	{
		if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
		{
			Narrative->OnStoryEvent.AddUniqueDynamic(this, &AKochCheckpoint::HandleStoryEvent);
		}
	}
}

bool AKochCheckpoint::IsOpen() const
{
	if (RequiredEvent.IsNone() || bOpened)
	{
		return true;
	}
	const UKochSaveSubsystem* Save = UKochSaveSubsystem::Get(this);
	return Save && Save->HasFiredEvent(RequiredEvent);
}

void AKochCheckpoint::HandleStoryEvent(FName EventName)
{
	if (EventName != RequiredEvent || bReached)
	{
		return;
	}
	bOpened = true; // before the save subsystem may have recorded the event
	// the player may already stand in the box (the doors opened around him)
	TArray<AActor*> Inside;
	Trigger->GetOverlappingActors(Inside, APawn::StaticClass());
	for (AActor* Actor : Inside)
	{
		FHitResult None;
		HandleOverlap(Trigger, Actor, nullptr, 0, false, None);
	}
}

void AKochCheckpoint::HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	const APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled() || !IsOpen())
	{
		return;
	}
	if (bProjectToGround)
	{
		// The cells are loaded now that the player is here: put the respawn spot 100 cm above the floor below him.
		bProjectToGround = false;
		FHitResult Floor;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(KochCheckpointFloor), false, OtherActor);
		const FVector From = OtherActor->GetActorLocation();
		if (GetWorld()->LineTraceSingleByChannel(Floor, From, From - FVector(0.0, 0.0, 500.0), ECC_Visibility, Params))
		{
			SettleAboveFloor(Floor.ImpactPoint);
		}
	}
	if (bIsRespawnPoint)
	{
		if (UKochCheckpointSubsystem* Checkpoints = UKochCheckpointSubsystem::Get(this))
		{
			Checkpoints->ReachCheckpoint(this);
		}
	}
	if (bReached)
	{
		return;
	}
	bReached = true;
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		if (!Objective.IsEmpty())
		{
			Narrative->SetObjective(Objective);
		}
		if (!StoryEvent.IsNone())
		{
			Narrative->NotifyStoryEvent(StoryEvent);
		}
	}
}

#undef LOCTEXT_NAMESPACE
