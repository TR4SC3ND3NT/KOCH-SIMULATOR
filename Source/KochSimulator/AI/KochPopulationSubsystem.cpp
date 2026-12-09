// See KochPopulationSubsystem.h.

#include "AI/KochPopulationSubsystem.h"
#include "AI/KochGuardSpawner.h"
#include "AI/KochPatrolRoute.h"
#include "AI/KochEnemyCharacter.h"
#include "AI/KochAwarenessComponent.h"
#include "AI/KochSquadSubsystem.h"
#include "World/KochCheckpointSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "ShooterWeapon.h"
#include "AIController.h"
#include "CollisionQueryParams.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Perception/AIPerceptionSystem.h"
#include "Perception/AISense_Sight.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	constexpr float KochPopUpdateInterval = 0.25f;     // s
	constexpr int32 KochPopMaxActiveGuards = 10;       // combat AI near the player (frame budget)
	constexpr float KochPopPlayerNavRadius = 4000.0f;  // cm of navmesh tiles around the player
	constexpr float KochPopGuardNavRadius = 2500.0f;   // cm around each guard (patrol legs are short)
	constexpr float KochPopArriveRadius = 130.0f;      // cm; "at the patrol point"
	constexpr float KochPopCalmNoticeScale = 2.0f;     // calm patrols take twice as long to notice (fair for strangers)
	constexpr float KochPopCalloutRadius = 4500.0f;    // cm; squad radio reach, keeps fights local
	constexpr float KochPopAlarmResponseRadius = 4500.0f; // cm; calm guards this close come to an alarm
	constexpr double KochPopAlarmHoldTime = 8.0;       // s without contact before Alarm cools to Search
	constexpr double KochPopMinSearchTime = 6.0;       // s of Search before it may calm down
	constexpr double KochPopMaxSearchTime = 45.0;      // s; Search always ends after this
	constexpr double KochPopSuspiciousHoldTime = 4.0;  // s of quiet before Suspicious calms down
	constexpr double KochPopCorpseScanInterval = 1.0;  // s
	constexpr double KochPopCorpseCheckInterval = 0.5; // s
	constexpr float KochPopCorpseSightRange = 2000.0f; // cm
	constexpr float KochPopCorpseSightCos = 0.42f;     // cos(65 deg) half-angle
	constexpr float KochPopRushRange = 2500.0f;        // cm; guards this close push a reloading player
	constexpr float KochPopRushTime = 2.5f;            // s
	constexpr int32 KochPopMaxRushers = 2;
	constexpr double KochPopBarkInterval = 4.0;        // s between two barks
	constexpr float KochPopBarkRange = 3000.0f;        // cm; barks farther away are not heard
	constexpr double KochPopNoNavWarnDelay = 5.0;      // s after start before warning about a missing navmesh
	const FName KochPopCorpseTag(TEXT("KochCorpse"));

	enum class EKochPopBark : uint8 { Suspicious, Spotted, Search, GiveUp, Body, Reload };

	// Player-facing barks: placeholders until the lore author writes them (String Table later).
	FText KochPopBarkText(EKochPopBark Bark)
	{
		switch (Bark)
		{
		case EKochPopBark::Suspicious: return NSLOCTEXT("KochPopulation", "BarkSuspicious", "TODO_LORE: guard bark, heard or glimpsed something and goes to look");
		case EKochPopBark::Spotted:    return NSLOCTEXT("KochPopulation", "BarkSpotted", "TODO_LORE: guard bark, spots the intruder and calls it in");
		case EKochPopBark::Search:     return NSLOCTEXT("KochPopulation", "BarkSearch", "TODO_LORE: guard bark, lost him, spreading out to search");
		case EKochPopBark::GiveUp:     return NSLOCTEXT("KochPopulation", "BarkGiveUp", "TODO_LORE: guard bark, gives up the search");
		case EKochPopBark::Body:       return NSLOCTEXT("KochPopulation", "BarkBody", "TODO_LORE: guard bark, finds a body and raises the alarm");
		default:                       return NSLOCTEXT("KochPopulation", "BarkReload", "TODO_LORE: guard bark, he is reloading, push him");
		}
	}

	bool KochPopIsCorpse(const ACharacter& Character)
	{
		if (Character.ActorHasTag(KochPopCorpseTag))
		{
			return true;
		}
		const AKochEnemyCharacter* Enemy = Cast<AKochEnemyCharacter>(&Character);
		return Enemy && !Enemy->IsAlive();
	}
}

UKochPopulationSubsystem* UKochPopulationSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UKochPopulationSubsystem>() : nullptr;
}

bool UKochPopulationSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochPopulationSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (UKochAlertSubsystem* Alert = InWorld.GetSubsystem<UKochAlertSubsystem>())
	{
		Alert->OnAlertChanged.AddUniqueDynamic(this, &UKochPopulationSubsystem::HandleAlertChanged);
	}
	if (UKochCheckpointSubsystem* Checkpoints = InWorld.GetSubsystem<UKochCheckpointSubsystem>())
	{
		RespawnHandle = Checkpoints->OnPlayerRespawned.AddUObject(this, &UKochPopulationSubsystem::HandlePlayerRespawned);
	}
}

void UKochPopulationSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(UpdateTimer);
		if (UKochCheckpointSubsystem* Checkpoints = World->GetSubsystem<UKochCheckpointSubsystem>())
		{
			Checkpoints->OnPlayerRespawned.Remove(RespawnHandle);
		}
	}
	Super::Deinitialize();
}

void UKochPopulationSubsystem::RegisterSpawner(AKochGuardSpawner* Spawner)
{
	UWorld* World = GetWorld();
	if (!Spawner || !World)
	{
		return;
	}
	Spawners.AddUnique(Spawner);
	if (!World->GetTimerManager().IsTimerActive(UpdateTimer))
	{
		World->GetTimerManager().SetTimer(UpdateTimer, this, &UKochPopulationSubsystem::Update, KochPopUpdateInterval, true);
		if (UKochSquadSubsystem* Squad = World->GetSubsystem<UKochSquadSubsystem>())
		{
			Squad->CalloutRadius = KochPopCalloutRadius;
		}
	}
}

void UKochPopulationSubsystem::UnregisterSpawner(AKochGuardSpawner* Spawner, bool bDespawnGuard)
{
	if (Spawner)
	{
		if (bDespawnGuard)
		{
			DespawnGuard(*Spawner);
		}
		Spawners.Remove(Spawner);
	}
}

int32 UKochPopulationSubsystem::GetActiveGuardCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
	{
		const AKochGuardSpawner* Spawner = Weak.Get();
		const AKochEnemyCharacter* Guard = Spawner ? Spawner->Guard.Get() : nullptr;
		Count += (Guard && Guard->IsAlive()) ? 1 : 0;
	}
	return Count;
}

////////////////////////////////////////////////////////////////////
// Update

void UKochPopulationSubsystem::Update()
{
	UWorld* World = GetWorld();
	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!World || !Player)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();

	KochNavigation::AddInvoker(*Player, KochPopPlayerNavRadius); // a respawned player is a new pawn
	KochNavigation::EnsureRuntimeNavMesh(*World, Player->GetActorLocation(), NavState);
	if (!bWarnedNoNavMesh && Now > KochPopNoNavWarnDelay && !KochNavigation::HasNavMesh(*World))
	{
		bWarnedNoNavMesh = true;
		UE_LOG(LogKochSimulator, Warning, TEXT("Population: no navmesh in this world, guards cannot walk. Enable invoker navigation "
			"(NavigationSystemV1 bGenerateNavigationOnlyAroundNavigationInvokers=True, RecastNavMesh RuntimeGeneration=Dynamic)."));
	}

	UpdateSpawning(*Player);
	for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
	{
		AKochGuardSpawner* Spawner = Weak.Get();
		AKochEnemyCharacter* Guard = Spawner ? Spawner->Guard.Get() : nullptr;
		if (Guard && Guard->IsAlive())
		{
			UpdatePatrol(*Spawner, *Guard, Now);
		}
	}
	UpdateSiteAlert(Now);

	if (Now >= NextCorpseScanTime)
	{
		NextCorpseScanTime = Now + KochPopCorpseScanInterval;
		CollectCorpses();
	}
	if (Now >= NextCorpseCheckTime)
	{
		NextCorpseCheckTime = Now + KochPopCorpseCheckInterval;
		CheckCorpses();
	}
	UpdateReloadRush(*Player);
}

void UKochPopulationSubsystem::UpdateSpawning(APawn& Player)
{
	const FVector PlayerLocation = Player.GetActorLocation();
	const UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this);
	const bool bCalmSite = !Alert || Alert->GetAlertLevel() == EKochAlertLevel::Calm;

	int32 Active = 0;
	TArray<AKochGuardSpawner*, TInlineAllocator<16>> Candidates;
	for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
	{
		AKochGuardSpawner* Spawner = Weak.Get();
		if (!Spawner || !Spawner->GuardClass)
		{
			continue;
		}
		const float Distance = FVector::Dist(Spawner->GetActorLocation(), PlayerLocation);
		AKochEnemyCharacter* Guard = Spawner->Guard.Get();
		if (Guard)
		{
			if (!Guard->IsAlive())
			{
				Spawner->bKilled = true; // stays down until the player respawns
				continue;
			}
			// Far, calm and unseen: remove him; he comes back when the player returns.
			const float GuardDistance = FVector::Dist(Guard->GetActorLocation(), PlayerLocation);
			if (bCalmSite && GuardDistance > Spawner->DespawnRadius && Guard->GetAwareness()->GetState() == EKochAwareness::Unaware
				&& !Guard->WasRecentlyRendered(1.0f))
			{
				DespawnGuard(*Spawner);
				continue;
			}
			++Active;
		}
		else if (!Spawner->bKilled && Distance < Spawner->ActivationRadius)
		{
			Candidates.Add(Spawner);
		}
	}

	// Nearest first, within the active budget.
	Candidates.Sort([&PlayerLocation](const AKochGuardSpawner& A, const AKochGuardSpawner& B)
	{
		return FVector::DistSquared(A.GetActorLocation(), PlayerLocation) < FVector::DistSquared(B.GetActorLocation(), PlayerLocation);
	});
	for (AKochGuardSpawner* Spawner : Candidates)
	{
		if (Active >= KochPopMaxActiveGuards)
		{
			break;
		}
		SpawnGuard(*Spawner, Player);
		Active += Spawner->Guard.IsValid() ? 1 : 0;
	}
}

void UKochPopulationSubsystem::SpawnGuard(AKochGuardSpawner& Spawner, APawn& Player)
{
	UWorld* World = GetWorld();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	const FRotator Rotation(0.0, Spawner.GetActorRotation().Yaw, 0.0);
	AKochEnemyCharacter* Guard = World->SpawnActor<AKochEnemyCharacter>(Spawner.GuardClass, Spawner.GetActorLocation(), Rotation, Params);
	if (!Guard)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Population: could not spawn %s at %s"), *GetNameSafe(Spawner.GuardClass), *Spawner.GetName());
		return;
	}
	if (!Guard->GetController())
	{
		Guard->SpawnDefaultController();
	}
	Guard->SetCalmWalkSpeed(Spawner.CalmWalkSpeed);
	Guard->ApplyCrowdOptimizations();
	UKochAwarenessComponent* Awareness = Guard->GetAwareness();
	Awareness->CalmNoticeScale = KochPopCalmNoticeScale;
	Awareness->bGlimpseMakesSuspicious = true;
	Awareness->OnStateChanged.AddUObject(this, &UKochPopulationSubsystem::HandleGuardStateChanged);
	KochNavigation::AddInvoker(*Guard, KochPopGuardNavRadius);
	// The sight sense starts with the first enemy; a player pawn that existed before is not picked up by itself.
	UAIPerceptionSystem::RegisterPerceptionStimuliSource(this, UAISense_Sight::StaticClass(), &Player);

	Spawner.Guard = Guard;
	Spawner.RouteIndex = 0;
	Spawner.RouteDirection = 1;
	Spawner.WaitUntil = 0.0;
	if (const AKochPatrolRoute* Route = Spawner.Route; Route && Route->Num() > 0)
	{
		Guard->SetAnchorLocation(Route->GetWorldPoint(0));
	}
}

void UKochPopulationSubsystem::DespawnGuard(AKochGuardSpawner& Spawner)
{
	if (AKochEnemyCharacter* Guard = Spawner.Guard.Get())
	{
		Guard->GetAwareness()->OnStateChanged.RemoveAll(this);
		if (AController* Controller = Guard->GetController())
		{
			Controller->Destroy(); // the AI controller would outlive the pawn otherwise
		}
		Guard->Destroy();
	}
	Spawner.Guard.Reset();
}

void UKochPopulationSubsystem::UpdatePatrol(AKochGuardSpawner& Spawner, AKochEnemyCharacter& Guard, double Now)
{
	if (Guard.GetAwareness()->GetState() != EKochAwareness::Unaware)
	{
		return;
	}
	const AKochPatrolRoute* Route = Spawner.Route;
	if (!Route || Route->Num() == 0)
	{
		// Posted: once back at the post, face the way the post faces (lowest focus priority; fighting tasks override it).
		AAIController* Controller = Cast<AAIController>(Guard.GetController());
		if (Controller && FVector::Dist2D(Guard.GetActorLocation(), Guard.GetAnchorLocation()) < KochPopArriveRadius)
		{
			Controller->SetFocalPoint(Spawner.GetActorLocation() + Spawner.GetActorForwardVector() * 1000.0, EAIFocusPriority::Default);
		}
		return;
	}

	const FVector Point = Route->GetWorldPoint(Spawner.RouteIndex);
	if (FVector::Dist2D(Guard.GetActorLocation(), Point) > KochPopArriveRadius)
	{
		Guard.SetAnchorLocation(Point); // also brings him back to the route after a search
		return;
	}
	if (Spawner.WaitUntil <= 0.0)
	{
		Spawner.WaitUntil = Now + Route->PickWaitTime();
		return;
	}
	if (Now >= Spawner.WaitUntil)
	{
		Spawner.RouteIndex = Route->NextIndex(Spawner.RouteIndex, Spawner.RouteDirection);
		Spawner.WaitUntil = 0.0;
		Guard.SetAnchorLocation(Route->GetWorldPoint(Spawner.RouteIndex));
	}
}

////////////////////////////////////////////////////////////////////
// Site alert

void UKochPopulationSubsystem::UpdateSiteAlert(double Now)
{
	UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this);
	if (!Alert)
	{
		return;
	}
	bool bContact = false;
	bool bSearching = false;
	bool bSuspicious = false;
	FVector ContactLocation = FVector::ZeroVector;
	for (TActorIterator<AKochEnemyCharacter> It(GetWorld()); It; ++It)
	{
		const UKochAwarenessComponent* Awareness = It->IsAlive() ? It->GetAwareness() : nullptr;
		if (!Awareness)
		{
			continue;
		}
		switch (Awareness->GetState())
		{
		case EKochAwareness::Engage:
		case EKochAwareness::Hunt:
			bContact = true;
			ContactLocation = Awareness->GetLastKnownLocation();
			break;
		case EKochAwareness::Search:
			bSearching = true;
			break;
		case EKochAwareness::Suspicious:
			bSuspicious = true;
			break;
		default:
			break;
		}
	}

	const double Quiet = Now - Alert->GetLastActivityTime();
	const double InLevel = Now - Alert->GetLevelStartTime();
	switch (Alert->GetAlertLevel())
	{
	case EKochAlertLevel::Alarm:
		if (bContact)
		{
			Alert->ReportContact(ContactLocation);
		}
		else if (Quiet > KochPopAlarmHoldTime)
		{
			Alert->SetAlertLevel(EKochAlertLevel::Search);
		}
		break;
	case EKochAlertLevel::Search:
		if (bContact)
		{
			Alert->RaiseAlert(EKochAlertLevel::Alarm, ContactLocation, nullptr);
		}
		else if ((!bSearching && InLevel > KochPopMinSearchTime) || InLevel > KochPopMaxSearchTime)
		{
			Alert->SetAlertLevel(EKochAlertLevel::Calm);
		}
		break;
	case EKochAlertLevel::Suspicious:
		if (!bSuspicious && !bSearching && !bContact && Quiet > KochPopSuspiciousHoldTime)
		{
			Alert->SetAlertLevel(EKochAlertLevel::Calm);
		}
		break;
	default:
		break;
	}
}

void UKochPopulationSubsystem::HandleAlertChanged(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel)
{
	const UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this);
	if (Alert && (NewLevel == EKochAlertLevel::Alarm || NewLevel == EKochAlertLevel::Search))
	{
		// Calm guards nearby come over and sweep the spot; whoever actually saw the player already hunts him.
		SendSearchOrders(Alert->GetLastAlertLocation(), KochPopAlarmResponseRadius);
	}
}

void UKochPopulationSubsystem::SendSearchOrders(const FVector& Location, float Radius)
{
	const float RadiusSq = FMath::Square(Radius);
	for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
	{
		const AKochGuardSpawner* Spawner = Weak.Get();
		AKochEnemyCharacter* Guard = Spawner ? Spawner->Guard.Get() : nullptr;
		if (Guard && Guard->IsAlive() && FVector::DistSquared(Guard->GetActorLocation(), Location) <= RadiusSq)
		{
			Guard->GetAwareness()->ReceiveSearchOrder(Location);
		}
	}
}

////////////////////////////////////////////////////////////////////
// Bodies

void UKochPopulationSubsystem::CollectCorpses()
{
	Corpses.RemoveAll([](const FKochCorpseRecord& Record) { return !Record.Actor.IsValid(); });
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		ACharacter* Character = *It;
		if (!KochPopIsCorpse(*Character))
		{
			continue;
		}
		const bool bKnown = Corpses.ContainsByPredicate([Character](const FKochCorpseRecord& Record) { return Record.Actor.Get() == Character; });
		if (!bKnown)
		{
			Corpses.Add({ Character, false });
		}
	}
}

void UKochPopulationSubsystem::CheckCorpses()
{
	UWorld* World = GetWorld();
	UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this);
	for (FKochCorpseRecord& Record : Corpses)
	{
		const ACharacter* Corpse = Cast<ACharacter>(Record.Actor.Get());
		if (Record.bDiscovered || !Corpse)
		{
			continue;
		}
		// The ragdoll slides away from the capsule: look at the body itself.
		const FVector BodyLocation = (Corpse->GetMesh() ? Corpse->GetMesh()->GetComponentLocation() : Corpse->GetActorLocation()) + FVector(0.0, 0.0, 20.0);
		for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
		{
			const AKochGuardSpawner* Spawner = Weak.Get();
			AKochEnemyCharacter* Guard = Spawner ? Spawner->Guard.Get() : nullptr;
			UKochAwarenessComponent* Awareness = Guard ? Guard->GetAwareness() : nullptr;
			if (!Awareness || !Guard->IsAlive() || Guard->IsBlinded() || Awareness->IsPassive() || Awareness->GetState() == EKochAwareness::Engage)
			{
				continue;
			}
			const FVector Eye = Guard->GetPawnViewLocation();
			const FVector ToBody = BodyLocation - Eye;
			const float Distance = ToBody.Size();
			if (Distance > KochPopCorpseSightRange || FVector::DotProduct(ToBody / FMath::Max(Distance, 1.0f), Guard->GetActorForwardVector()) < KochPopCorpseSightCos)
			{
				continue;
			}
			FCollisionQueryParams Params(SCENE_QUERY_STAT(KochCorpseSight), false, Guard);
			Params.AddIgnoredActor(Corpse);
			if (World->LineTraceTestByChannel(Eye, BodyLocation, ECC_Visibility, Params))
			{
				continue;
			}
			Record.bDiscovered = true;
			Bark(static_cast<uint8>(EKochPopBark::Body), *Guard);
			Awareness->ReceiveSearchOrder(BodyLocation);
			if (Alert)
			{
				Alert->RaiseAlert(EKochAlertLevel::Alarm, BodyLocation, Guard);
			}
			break;
		}
	}
}

////////////////////////////////////////////////////////////////////
// Reload rush, barks, reset

void UKochPopulationSubsystem::UpdateReloadRush(const APawn& Player)
{
	bool bReloading = false;
	Player.ForEachAttachedActors([&bReloading](AActor* Attached)
	{
		const AShooterWeapon* Weapon = Cast<AShooterWeapon>(Attached);
		bReloading = Weapon && Weapon->IsReloading();
		return !bReloading; // stop at the first reloading weapon
	});
	if (bReloading && !bPlayerWasReloading)
	{
		const FVector PlayerLocation = Player.GetActorLocation();
		int32 Rushers = 0;
		const AKochEnemyCharacter* FirstRusher = nullptr;
		for (TActorIterator<AKochEnemyCharacter> It(GetWorld()); It && Rushers < KochPopMaxRushers; ++It)
		{
			UKochAwarenessComponent* Awareness = It->IsAlive() ? It->GetAwareness() : nullptr;
			if (Awareness && Awareness->GetState() == EKochAwareness::Engage && FVector::Dist(It->GetActorLocation(), PlayerLocation) < KochPopRushRange)
			{
				Awareness->RequestRush(KochPopRushTime);
				FirstRusher = FirstRusher ? FirstRusher : *It;
				++Rushers;
			}
		}
		if (FirstRusher)
		{
			Bark(static_cast<uint8>(EKochPopBark::Reload), *FirstRusher);
		}
	}
	bPlayerWasReloading = bReloading;
}

void UKochPopulationSubsystem::HandleGuardStateChanged(UKochAwarenessComponent* Source, EKochAwareness OldState, EKochAwareness NewState)
{
	const AActor* Guard = Source ? Source->GetOwner() : nullptr;
	if (!Guard)
	{
		return;
	}
	if (OldState == EKochAwareness::Unaware)
	{
		// The post's facing must not steer him while he moves with a purpose.
		const APawn* GuardPawn = Cast<APawn>(Guard);
		if (AAIController* Controller = GuardPawn ? Cast<AAIController>(GuardPawn->GetController()) : nullptr)
		{
			Controller->ClearFocus(EAIFocusPriority::Default);
		}
	}
	switch (NewState)
	{
	case EKochAwareness::Suspicious:
		Bark(static_cast<uint8>(EKochPopBark::Suspicious), *Guard);
		break;
	case EKochAwareness::Engage:
		if (OldState != EKochAwareness::Hunt) // a re-acquire mid-fight needs no new shout
		{
			Bark(static_cast<uint8>(EKochPopBark::Spotted), *Guard);
		}
		break;
	case EKochAwareness::Search:
		if (OldState == EKochAwareness::Hunt)
		{
			Bark(static_cast<uint8>(EKochPopBark::Search), *Guard);
		}
		break;
	case EKochAwareness::Unaware:
		if (OldState == EKochAwareness::Search)
		{
			Bark(static_cast<uint8>(EKochPopBark::GiveUp), *Guard);
		}
		break;
	default:
		break;
	}
}

void UKochPopulationSubsystem::Bark(uint8 Line, const AActor& Speaker)
{
	const UWorld* World = GetWorld();
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (!Player || Now - LastBarkTime < KochPopBarkInterval || FVector::Dist(Player->GetActorLocation(), Speaker.GetActorLocation()) > KochPopBarkRange)
	{
		return;
	}
	LastBarkTime = Now;
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->ShowSubtitle(NSLOCTEXT("KochPopulation", "BarkSpeaker", "Guard"), KochPopBarkText(static_cast<EKochPopBark>(Line)), 2.5f);
	}
}

void UKochPopulationSubsystem::HandlePlayerRespawned(APawn* NewPawn)
{
	ResetPopulation();
}

void UKochPopulationSubsystem::ResetPopulation()
{
	for (const TWeakObjectPtr<AKochGuardSpawner>& Weak : Spawners)
	{
		if (AKochGuardSpawner* Spawner = Weak.Get())
		{
			DespawnGuard(*Spawner);
			Spawner->bKilled = false;
			Spawner->WaitUntil = 0.0;
		}
	}
	Corpses.Reset();
	bPlayerWasReloading = false;
	if (UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this))
	{
		Alert->SetAlertLevel(EKochAlertLevel::Calm);
	}
}
