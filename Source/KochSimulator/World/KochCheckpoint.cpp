// See KochCheckpoint.h.

#include "World/KochCheckpoint.h"
#include "World/KochCheckpointSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Components/ArrowComponent.h"
#include "Components/BoxComponent.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "CollisionQueryParams.h"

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
	if (bProjectToGround)
	{
		// The cells are loaded now that the player is here: put the respawn spot 100 cm above the floor below him.
		bProjectToGround = false;
		FHitResult Floor;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(KochCheckpointFloor), false, OtherActor);
		const FVector From = OtherActor->GetActorLocation();
		if (GetWorld()->LineTraceSingleByChannel(Floor, From, From - FVector(0.0, 0.0, 500.0), ECC_Visibility, Params))
		{
			SetActorLocation(Floor.ImpactPoint + FVector(0.0, 0.0, 100.0));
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
