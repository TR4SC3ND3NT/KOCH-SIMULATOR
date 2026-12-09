// See KochCheckpoint.h.

#include "World/KochCheckpoint.h"
#include "World/KochCheckpointSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Components/ArrowComponent.h"
#include "Components/BoxComponent.h"
#include "GameFramework/Pawn.h"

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
}

void AKochCheckpoint::HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	const APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled())
	{
		return;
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
