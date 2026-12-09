// See KochGuardSpawner.h.

#include "AI/KochGuardSpawner.h"
#include "AI/KochPopulationSubsystem.h"
#include "AI/KochEnemyCharacter.h"
#include "Components/ArrowComponent.h"
#include "Components/SceneComponent.h"

AKochGuardSpawner::AKochGuardSpawner()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

#if WITH_EDITORONLY_DATA
	Arrow = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("Arrow"));
	if (Arrow)
	{
		Arrow->SetupAttachment(RootComponent);
		Arrow->ArrowSize = 1.5f;
	}
#endif
}

void AKochGuardSpawner::BeginPlay()
{
	Super::BeginPlay();
	if (UKochPopulationSubsystem* Population = UKochPopulationSubsystem::Get(this))
	{
		Population->RegisterSpawner(this);
	}
}

void AKochGuardSpawner::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UKochPopulationSubsystem* Population = UKochPopulationSubsystem::Get(this))
	{
		// On level teardown the world removes the guard itself.
		const bool bDespawn = EndPlayReason == EEndPlayReason::Destroyed || EndPlayReason == EEndPlayReason::RemovedFromWorld;
		Population->UnregisterSpawner(this, bDespawn);
	}
	Super::EndPlay(EndPlayReason);
}
