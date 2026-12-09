// See KochCheckpointSubsystem.h.

#include "World/KochCheckpointSubsystem.h"
#include "World/KochCheckpoint.h"
#include "Combat/KochKillFeedSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	constexpr float KochCheckpointBindRetry = 0.25f; // s
	const FName KochCheckpointPlayerDiedEvent(TEXT("Player.Died"));
}

UKochCheckpointSubsystem* UKochCheckpointSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UKochCheckpointSubsystem>() : nullptr;
}

AActor* UKochCheckpointSubsystem::FindRespawnPoint(const UObject* WorldContextObject)
{
	const UKochCheckpointSubsystem* Subsystem = Get(WorldContextObject);
	return Subsystem ? Subsystem->Active.Get() : nullptr;
}

bool UKochCheckpointSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochCheckpointSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (UKochKillFeedSubsystem* KillFeed = InWorld.GetSubsystem<UKochKillFeedSubsystem>())
	{
		KillFeed->OnKill.AddUniqueDynamic(this, &UKochCheckpointSubsystem::HandleKill);
	}
	if (UKochNarrativeSubsystem* Narrative = InWorld.GetSubsystem<UKochNarrativeSubsystem>())
	{
		Narrative->OnStoryEvent.AddUniqueDynamic(this, &UKochCheckpointSubsystem::HandleStoryEvent);
	}
	TryBindPlayerController();
	if (!BoundController.IsValid())
	{
		InWorld.GetTimerManager().SetTimer(BindTimer, this, &UKochCheckpointSubsystem::TryBindPlayerController, KochCheckpointBindRetry, true);
	}
}

void UKochCheckpointSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BindTimer);
	}
	if (APlayerController* Controller = BoundController.Get())
	{
		Controller->OnPossessedPawnChanged.RemoveDynamic(this, &UKochCheckpointSubsystem::HandlePossessedPawnChanged);
	}
	Super::Deinitialize();
}

void UKochCheckpointSubsystem::TryBindPlayerController()
{
	UWorld* World = GetWorld();
	APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	if (!Controller)
	{
		return;
	}
	BoundController = Controller;
	bHadPawn = Controller->GetPawn() != nullptr;
	Controller->OnPossessedPawnChanged.AddUniqueDynamic(this, &UKochCheckpointSubsystem::HandlePossessedPawnChanged);
	World->GetTimerManager().ClearTimer(BindTimer);
}

void UKochCheckpointSubsystem::ReachCheckpoint(AKochCheckpoint* Checkpoint)
{
	const AKochCheckpoint* Current = Active.Get();
	if (Checkpoint && Checkpoint != Current && (!Current || Checkpoint->GetOrder() > Current->GetOrder()))
	{
		Active = Checkpoint;
		UE_LOG(LogKochSimulator, Log, TEXT("Checkpoint reached: %s"), *Checkpoint->GetName());
	}
}

void UKochCheckpointSubsystem::HandleKill(const FKochKillInfo& Kill)
{
	if (Kill.bVictimIsPlayer)
	{
		ReportPlayerDied();
	}
}

void UKochCheckpointSubsystem::HandleStoryEvent(FName EventName)
{
	if (EventName == KochCheckpointPlayerDiedEvent)
	{
		bDeathReported = true;
	}
}

void UKochCheckpointSubsystem::ReportPlayerDied()
{
	if (bDeathReported)
	{
		return;
	}
	bDeathReported = true;
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->NotifyStoryEvent(KochCheckpointPlayerDiedEvent);
	}
}

void UKochCheckpointSubsystem::HandlePossessedPawnChanged(APawn* OldPawn, APawn* NewPawn)
{
	if (!NewPawn)
	{
		return; // the dead pawn being destroyed; the new one follows
	}
	if (bHadPawn)
	{
		ReportPlayerDied(); // deaths that did not go through the kill feed (falls, scripted kills)
		OnPlayerRespawned.Broadcast(NewPawn);
	}
	bHadPawn = true;
	bDeathReported = false;
}
