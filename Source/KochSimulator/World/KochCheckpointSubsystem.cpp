// See KochCheckpointSubsystem.h.

#include "World/KochCheckpointSubsystem.h"
#include "World/KochCheckpoint.h"
#include "Combat/KochKillFeedSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "AI/KochEnemyCharacter.h"
#include "AI/KochAwarenessComponent.h"
#include "CollisionQueryParams.h"
#include "EngineUtils.h"
#include "KochSimulator.h"

namespace
{
	constexpr float KochCheckpointBindRetry = 0.25f; // s
	const FName KochCheckpointPlayerDiedEvent(TEXT("Player.Died"));
	constexpr float KochCheckpointWatchRange = 4000.0f; // cm; an aware enemy this close with sight makes a checkpoint unsafe
}

UKochCheckpointSubsystem* UKochCheckpointSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UKochCheckpointSubsystem>() : nullptr;
}

AActor* UKochCheckpointSubsystem::FindRespawnPoint(const UObject* WorldContextObject)
{
	const UKochCheckpointSubsystem* Subsystem = Get(WorldContextObject);
	return Subsystem ? Subsystem->PickRespawnCheckpoint() : nullptr;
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
	if (Checkpoint)
	{
		Reached.AddUnique(Checkpoint);
	}
	if (Checkpoint && Checkpoint != Current && (!Current || Checkpoint->GetOrder() > Current->GetOrder()))
	{
		Active = Checkpoint;
		UE_LOG(LogKochSimulator, Log, TEXT("Checkpoint reached: %s"), *Checkpoint->GetName());
		OnCheckpointReached.Broadcast(Checkpoint);
	}
}

void UKochCheckpointSubsystem::RestoreCheckpoint(AKochCheckpoint* Checkpoint)
{
	if (!Checkpoint)
	{
		return;
	}
	Checkpoint->MarkReached();
	if (!Checkpoint->IsRespawnPoint())
	{
		return;
	}
	Reached.AddUnique(Checkpoint);
	const AKochCheckpoint* Current = Active.Get();
	if (!Current || Checkpoint->GetOrder() > Current->GetOrder())
	{
		Active = Checkpoint;
	}
}

AKochCheckpoint* UKochCheckpointSubsystem::FindCheckpointById(FName SaveId) const
{
	for (TActorIterator<AKochCheckpoint> It(GetWorld()); It; ++It)
	{
		if (It->GetSaveId() == SaveId)
		{
			return *It;
		}
	}
	return nullptr;
}

bool UKochCheckpointSubsystem::GetNextWaypoint(FVector& OutLocation)
{
	// checkpoints are not spatially loaded (placed by the AI scripts), so one scan finds them all; cached after it
	if (!bWaypointsScanned)
	{
		bWaypointsScanned = true;
		for (TActorIterator<AKochCheckpoint> It(GetWorld()); It; ++It)
		{
			if (It->IsWaypoint())
			{
				Waypoints.Add(*It);
			}
		}
		Waypoints.Sort([](const TWeakObjectPtr<AKochCheckpoint>& A, const TWeakObjectPtr<AKochCheckpoint>& B)
		{
			return A.IsValid() && B.IsValid() && A->GetOrder() < B->GetOrder();
		});
	}
	const int32 ActiveOrder = Active.IsValid() ? Active->GetOrder() : 0;
	for (const TWeakObjectPtr<AKochCheckpoint>& Weak : Waypoints)
	{
		const AKochCheckpoint* Checkpoint = Weak.Get();
		if (Checkpoint && !Checkpoint->IsReached() && Checkpoint->GetOrder() > ActiveOrder)
		{
			OutLocation = Checkpoint->GetActorLocation();
			return true;
		}
	}
	return false;
}

AKochCheckpoint* UKochCheckpointSubsystem::PickRespawnCheckpoint() const
{
	UWorld* World = GetWorld();
	TArray<AKochCheckpoint*, TInlineAllocator<8>> Candidates;
	for (const TWeakObjectPtr<AKochCheckpoint>& Weak : Reached)
	{
		if (AKochCheckpoint* Checkpoint = Weak.Get())
		{
			Candidates.Add(Checkpoint);
		}
	}
	Candidates.Sort([](const AKochCheckpoint& A, const AKochCheckpoint& B) { return A.GetOrder() > B.GetOrder(); });
	for (AKochCheckpoint* Checkpoint : Candidates)
	{
		const FVector Spot = Checkpoint->GetActorLocation() + FVector(0.0, 0.0, 60.0);
		bool bWatched = false;
		for (TActorIterator<AKochEnemyCharacter> It(World); It && !bWatched; ++It)
		{
			const UKochAwarenessComponent* Awareness = It->IsAlive() ? It->GetAwareness() : nullptr;
			if (!Awareness || Awareness->IsPassive() || Awareness->GetState() == EKochAwareness::Unaware
				|| FVector::Dist(It->GetActorLocation(), Spot) > KochCheckpointWatchRange)
			{
				continue;
			}
			FCollisionQueryParams Params(SCENE_QUERY_STAT(KochCheckpointWatch), false, *It);
			bWatched = !World->LineTraceTestByChannel(It->GetPawnViewLocation(), Spot, ECC_Visibility, Params);
		}
		if (!bWatched)
		{
			return Checkpoint;
		}
	}
	return Active.Get();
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
