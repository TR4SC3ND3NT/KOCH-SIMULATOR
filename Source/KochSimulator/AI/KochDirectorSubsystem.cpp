// See KochDirectorSubsystem.h. Pacing numbers follow Valve's Director scripts (SustainPeak 5-10 s, BuildUp >= 15 s) and
// Booth's talk (relax 30-45 s); the menace gauge follows "The Perfect Organism: The AI of Alien: Isolation" (Game Developer).
// https://developer.valvesoftware.com/wiki/Left_4_Dead_2/Scripting/Director_Scripts
// https://www.gamedeveloper.com/design/the-perfect-organism-the-ai-of-alien-isolation

#include "AI/KochDirectorSubsystem.h"
#include "AI/KochHunter.h"
#include "Save/KochSaveSubsystem.h"
#include "AI/KochAwarenessComponent.h"
#include "AI/KochDifficultySubsystem.h"
#include "AI/KochEnemyCharacter.h"
#include "AI/KochNavigation.h"
#include "AI/KochPopulationSubsystem.h"
#include "Combat/KochKillFeedSubsystem.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Narrative/KochStoryFlowSubsystem.h"
#include "World/KochCheckpointSubsystem.h"
#include "ShooterCharacter.h"
#include "AIController.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "NavigationSystem.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	TAutoConsoleVariable<int32> CVarKochHunter(
		TEXT("koch.Hunter"), 1,
		TEXT("1 = the KOCH hunter stalks the player after the gate; 0 = never."),
		ECVF_Default);

	TAutoConsoleVariable<int32> CVarKochDirectorDebug(
		TEXT("koch.DirectorDebug"), 0,
		TEXT("1 = log the director's intensity, pacing and menace every update."),
		ECVF_Default);

	const TCHAR* KochHunterClassPath = TEXT("/Game/KochSimulator/Characters/Hunter/BP_Enemy_Hunter.BP_Enemy_Hunter_C");

	constexpr float KochDirUpdate = 0.5f;           // s
	constexpr float KochDirHurtWeight = 1.6f;       // intensity per share of health lost (a third of his health ~ +0.5)
	constexpr float KochDirKillWeight = 0.08f;      // per kill by the player
	constexpr float KochDirAlarmRate = 0.03f;       // per s while the site is in Alarm
	constexpr float KochDirDecayRate = 0.05f;       // per s once he has not been hurt for KochDirDecayDelay
	constexpr double KochDirDecayDelay = 5.0;       // s
	constexpr float KochDirPeakAt = 0.85f;
	constexpr double KochDirPeakMin = 5.0;          // s held at the peak
	constexpr double KochDirPeakMax = 10.0;
	constexpr double KochDirRelaxMin = 30.0;        // s of breather
	constexpr double KochDirRelaxMax = 45.0;
	constexpr float KochDirRelaxEnd = 0.25f;        // intensity below which Relax may end
	constexpr double KochDirHunterDelay = 40.0;     // s after the gate before the hunter appears
	constexpr double KochDirHintInterval = 12.0;    // s between area hints
	constexpr float KochDirHintRadius = 1800.0f;    // cm: the hint lands this far around the player (never on him)
	constexpr float KochDirMenaceRange = 1500.0f;   // cm
	constexpr float KochDirMenaceRise = 0.07f;      // per s while he is close and in sight (~15 s on top of the player)
	constexpr float KochDirMenaceFall = 0.03f;      // per s otherwise
	constexpr float KochDirSpawnMin = 2600.0f;      // cm from the player (inside the player's 40 m navmesh, UKochPopulationSubsystem)
	constexpr float KochDirSpawnMax = 3800.0f;
}

namespace
{
	TAutoConsoleVariable<int32> CVarKochHordes(
		TEXT("koch.Hordes"), 1,
		TEXT("1 = the director sends hordes and specials after the gate (Left 4 Dead pacing); 0 = only the placed guards."),
		ECVF_Default);

	TAutoConsoleVariable<int32> CVarKochDirectorMaxAlive(
		TEXT("koch.DirectorMaxAlive"), 12,
		TEXT("The director sends no one while this many combat AI live: its own plus the placed guards (frame budget, MetaHuman bodies: the decided 10 plus 2 specials; measure fps before raising)."),
		ECVF_Default);

	// Horde bodies: the placed squad types (the level references them, so they are cooked). Specials live in a cooked folder.
	const TCHAR* KochHordeClassPaths[] = {
		TEXT("/Game/Developers/Azamat/Enemies/Guard/BP_Enemy_Guard.BP_Enemy_Guard_C"),
		TEXT("/Game/Developers/Azamat/Enemies/Interceptor/BP_Enemy_Interceptor.BP_Enemy_Interceptor_C"),
		TEXT("/Game/Developers/Azamat/Enemies/Flanker/BP_Enemy_Flanker.BP_Enemy_Flanker_C"),
		TEXT("/Game/Developers/Azamat/Enemies/Guard/BP_Enemy_Guard.BP_Enemy_Guard_C"),   // guards twice: the common one
	};
	struct FKochSpecialEntry { const TCHAR* Path; float Weight; };
	const FKochSpecialEntry KochSpecialClassPaths[] = {
		{ TEXT("/Game/KochSimulator/Characters/Specials/BP_Enemy_Charger.BP_Enemy_Charger_C"), 3.0f },
		{ TEXT("/Game/KochSimulator/Characters/Specials/BP_Enemy_Gasser.BP_Enemy_Gasser_C"), 3.0f },
		{ TEXT("/Game/KochSimulator/Characters/Specials/BP_Enemy_Hook.BP_Enemy_Hook_C"), 2.0f },
		{ TEXT("/Game/KochSimulator/Characters/Specials/BP_Enemy_Elite.BP_Enemy_Elite_C"), 1.5f },
		{ TEXT("/Game/Developers/Azamat/Enemies/Heavy/BP_Enemy_Heavy.BP_Enemy_Heavy_C"), 1.5f },
	};

	constexpr double KochHordeIntervalMin = 75.0;   // s between hordes in BuildUp
	constexpr double KochHordeIntervalMax = 120.0;
	constexpr double KochSpecialIntervalMin = 35.0; // s between specials
	constexpr double KochSpecialIntervalMax = 55.0;
	constexpr int32 KochMaxSpecialsAlive = 2;
	constexpr float KochHordeMinDistance = 2200.0f; // cm: spawned out of sight, this far at least
	constexpr float KochHordeMaxDistance = 3800.0f; // the player's navmesh reaches 40 m
	constexpr float KochStragglerDistance = 6000.0f;
	constexpr double KochStragglerAge = 40.0;       // s
	constexpr double KochFinaleSeconds = 90.0;      // default hold-out; koch.FinaleSeconds shortens it (showcase video)
	TAutoConsoleVariable<float> CVarKochFinaleSeconds(TEXT("koch.FinaleSeconds"), 0.0f, TEXT("> 0: the finale hold-out lasts this many seconds instead of 90 (showcase video)."), ECVF_Default);
	double KochFinaleLength() { const float S = CVarKochFinaleSeconds.GetValueOnGameThread(); return S > 0.0f ? S : KochFinaleSeconds; }
	constexpr double KochFinaleWaveInterval = 16.0;
	constexpr double KochFinaleSpecialInterval = 24.0;
}

UKochDirectorSubsystem* UKochDirectorSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UKochDirectorSubsystem>() : nullptr;
}

bool UKochDirectorSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochDirectorSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// only the story map has a campaign to pace (the menu and test maps have none)
	if (!UKochStoryFlowSubsystem::IsPrologueWorld(InWorld))
	{
		return;
	}
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->OnStoryEvent.AddUniqueDynamic(this, &UKochDirectorSubsystem::HandleStoryEvent);
	}
	if (UKochKillFeedSubsystem* KillFeed = InWorld.GetSubsystem<UKochKillFeedSubsystem>())
	{
		KillFeed->OnKill.AddUniqueDynamic(this, &UKochDirectorSubsystem::HandleKill);
	}
	if (UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this))
	{
		Alert->OnAlertChanged.AddUniqueDynamic(this, &UKochDirectorSubsystem::HandleAlertChanged);
	}
	if (UKochCheckpointSubsystem* Checkpoints = UKochCheckpointSubsystem::Get(this))
	{
		RespawnHandle = Checkpoints->OnPlayerRespawned.AddUObject(this, &UKochDirectorSubsystem::HandlePlayerRespawned);
	}
	if (UKochSaveSubsystem* Save = UKochSaveSubsystem::Get(this))
	{
		RestoredHandle = Save->OnRestored.AddUObject(this, &UKochDirectorSubsystem::HandleRestored);
	}
	PacingSince = InWorld.GetTimeSeconds();
	InWorld.GetTimerManager().SetTimer(UpdateTimer, this, &UKochDirectorSubsystem::Update, KochDirUpdate, true);
}

void UKochDirectorSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(UpdateTimer);
	}
	if (UKochCheckpointSubsystem* Checkpoints = UKochCheckpointSubsystem::Get(this))
	{
		Checkpoints->OnPlayerRespawned.Remove(RespawnHandle);
	}
	if (UKochSaveSubsystem* Save = UKochSaveSubsystem::Get(this))
	{
		Save->OnRestored.Remove(RestoredHandle);
	}
	if (AShooterCharacter* Player = Cast<AShooterCharacter>(BoundPawn.Get()))
	{
		Player->OnDamaged.RemoveDynamic(this, &UKochDirectorSubsystem::HandlePlayerDamaged);
	}
	Super::Deinitialize();
}

void UKochDirectorSubsystem::TryBindPlayer()
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (Pawn == BoundPawn.Get())
	{
		return;
	}
	if (AShooterCharacter* Old = Cast<AShooterCharacter>(BoundPawn.Get()))
	{
		Old->OnDamaged.RemoveDynamic(this, &UKochDirectorSubsystem::HandlePlayerDamaged);
	}
	BoundPawn = Pawn;
	LastLifePercent = 1.0f;
	if (AShooterCharacter* Player = Cast<AShooterCharacter>(Pawn))
	{
		Player->OnDamaged.AddUniqueDynamic(this, &UKochDirectorSubsystem::HandlePlayerDamaged);
	}
}

////////////////////////////////////////////////////////////////////
// Intensity

void UKochDirectorSubsystem::AddIntensity(float Amount)
{
	Intensity = FMath::Clamp(Intensity + Amount, 0.0f, 1.0f);
}

void UKochDirectorSubsystem::HandlePlayerDamaged(float LifePercent)
{
	const float Lost = LastLifePercent - LifePercent;
	LastLifePercent = LifePercent;
	if (Lost > 0.0f)
	{
		AddIntensity(Lost * KochDirHurtWeight);
		LastHurtTime = GetWorld()->GetTimeSeconds();
	}
}

void UKochDirectorSubsystem::HandleKill(const FKochKillInfo& Kill)
{
	if (Kill.bKillerIsPlayer && !Kill.bVictimIsPlayer)
	{
		AddIntensity(KochDirKillWeight);
	}
}

void UKochDirectorSubsystem::HandleAlertChanged(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel)
{
	bAlarm = NewLevel == EKochAlertLevel::Alarm;
}

void UKochDirectorSubsystem::HandleStoryEvent(FName EventName)
{
	static const FName GateWon(TEXT("Gate.Won"));
	static const FName BossStart(TEXT("Boss.Start"));
	static const FName PrologueEnd(TEXT("Prologue.End"));
	static const FName BossDefeated(TEXT("Boss.Defeated"));
	static const FName AlarmRaised(TEXT("Alarm.Raised"));
	static const FName FinaleStart(TEXT("Finale.Start"));
	static const FName GardenReached(TEXT("Garden.Reached"));
	const double Now = GetWorld()->GetTimeSeconds();
	if (EventName == GateWon)
	{
		bCampaign = true;
		if (HunterDueTime < 0.0)
		{
			HunterDueTime = Now + KochDirHunterDelay;
		}
	}
	else if (EventName == BossStart || EventName == PrologueEnd)
	{
		// a duel or the end: the hunter and the hordes keep out of it
		bBossFight = EventName == BossStart;
		BeginRetreat(Now, 600.0f, 600.0f);
	}
	else if (EventName == BossDefeated)
	{
		bBossFight = false;
		SetPacing(EKochPacing::Relax, Now);
		RetreatUntil = FMath::Min(RetreatUntil, Now + 30.0); // the hunter comes back for the garden
	}
	else if (EventName == FName(TEXT("Boss.Aborted")))
	{
		bBossFight = false;
		RetreatUntil = FMath::Min(RetreatUntil, Now + 45.0);
	}
	else if (EventName == FinaleStart && !IsFinaleRunning())
	{
		// the crescendo: waves until the doors open, whatever the pacing says
		FinaleUntil = Now + KochFinaleLength();
		NextFinaleWave = Now + 2.0;
		NextFinaleSpecial = Now + 10.0;
		BeginRetreat(Now, KochFinaleLength() + 30.0f, KochFinaleLength() + 30.0f); // the hunter is not part of it
	}
	else if (const APawn* Player = BoundPawn.Get())
	{
		// panic events: the lockdown answers the first alarm and the garden with a horde
		const bool bAlarmPanic = EventName == AlarmRaised && bCampaign && !bFirstAlarmPanic;
		if ((bAlarmPanic || EventName == GardenReached) && CanSpawnNow())
		{
			bFirstAlarmPanic |= bAlarmPanic;
			SpawnHorde(*Player, bAlarmPanic ? FMath::Max(2, HordeSize() - 2) : HordeSize());
		}
	}
}

void UKochDirectorSubsystem::HandlePlayerRespawned(APawn* NewPawn)
{
	Intensity = 0.0f;
	Menace = 0.0f;
	LastLifePercent = 1.0f;
	const double Now = GetWorld()->GetTimeSeconds();
	SetPacing(EKochPacing::Relax, Now);
	bRetreating = false; // re-pick the spot: the old one was chosen around where he died
	BeginRetreat(Now, IsFinaleRunning() ? KochFinaleLength() + 30.0f : 45.0f, IsFinaleRunning() ? KochFinaleLength() + 30.0f : 60.0f); // never the first thing he sees after a death
	// the director's enemies go with the death (the placed guards reset in the population); a finale starts over
	for (const FDirectorSpawn& Entry : Spawned)
	{
		if (AKochEnemyCharacter* Enemy = Entry.Enemy.Get(); Enemy && Enemy->IsAlive())
		{
			if (AController* Brain = Enemy->GetController())
			{
				Brain->Destroy();
			}
			Enemy->Destroy();
		}
	}
	Spawned.Reset();
	NextHordeTime = 0.0;
	if (IsFinaleRunning())
	{
		FinaleUntil = Now + KochFinaleLength();
		NextFinaleWave = Now + 6.0;
		NextFinaleSpecial = Now + 15.0;
	}
}

////////////////////////////////////////////////////////////////////
// Update

void UKochDirectorSubsystem::Update()
{
	TryBindPlayer();
	const APawn* Player = BoundPawn.Get();
	if (!Player)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	// an alarm builds pressure only while the director is building up; in Relax the player gets his breather even if
	// the site stays on alert (L4D: intensity always decays in the relax phase)
	if (bAlarm && Pacing == EKochPacing::BuildUp)
	{
		AddIntensity(KochDirAlarmRate * KochDirUpdate);
	}
	if (Pacing == EKochPacing::Relax || (Now - LastHurtTime > KochDirDecayDelay && !bAlarm))
	{
		AddIntensity(-KochDirDecayRate * KochDirUpdate * (Pacing == EKochPacing::Relax ? 2.0f : 1.0f));
	}
	UpdatePacing(Now);
	UpdateHunter(*Player, Now);
	UpdatePopulation(*Player, Now);

	if (CVarKochDirectorDebug.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogKochSimulator, Display, TEXT("Director: intensity %.2f pacing %d menace %.2f hunter %s%s"), Intensity,
			static_cast<int32>(Pacing), Menace, Hunter.IsValid() ? TEXT("yes") : TEXT("no"), bRetreating ? TEXT(" (away)") : TEXT(""));
	}
}

void UKochDirectorSubsystem::SetPacing(EKochPacing NewPacing, double Now)
{
	if (Pacing == NewPacing)
	{
		return;
	}
	Pacing = NewPacing;
	PacingSince = Now;
	OnPacingChanged.Broadcast(NewPacing);
}

void UKochDirectorSubsystem::UpdatePacing(double Now)
{
	const double InState = Now - PacingSince;
	switch (Pacing)
	{
	case EKochPacing::BuildUp:
		if (Intensity >= KochDirPeakAt)
		{
			SetPacing(EKochPacing::Peak, Now);
		}
		break;
	case EKochPacing::Peak:
		if (InState >= FMath::Lerp(KochDirPeakMin, KochDirPeakMax, static_cast<double>(Intensity)))
		{
			SetPacing(EKochPacing::Relax, Now);
			BeginRetreat(Now, KochDirRelaxMin, KochDirRelaxMax);
		}
		break;
	case EKochPacing::Relax:
		// a breather has an end even if the player keeps fighting the placed guards
		if (InState >= KochDirRelaxMin && (Intensity <= KochDirRelaxEnd || InState >= KochDirRelaxMax * 1.5))
		{
			SetPacing(EKochPacing::BuildUp, Now);
		}
		break;
	}
}

////////////////////////////////////////////////////////////////////
// Hunter

bool UKochDirectorSubsystem::GetHunterHint(FVector& OutLocation) const
{
	OutLocation = HunterHint;
	return bHasHint;
}

bool UKochDirectorSubsystem::ShouldHunterRetreat() const
{
	return bRetreating || UKochCinematicSubsystem::IsCinematicPlaying(this);
}

void UKochDirectorSubsystem::ReportHunterDowned()
{
	const double Now = GetWorld()->GetTimeSeconds();
	Menace = 0.0f;
	SetPacing(EKochPacing::Relax, Now);
	BeginRetreat(Now, 90.0f, 120.0f);
}

void UKochDirectorSubsystem::BeginRetreat(double Now, float MinSeconds, float MaxSeconds)
{
	RetreatUntil = FMath::Max(RetreatUntil, Now + FMath::FRandRange(MinSeconds, MaxSeconds));
	if (!bRetreating)
	{
		bRetreating = true;
		if (const APawn* Player = BoundPawn.Get())
		{
			PickRetreatLocation(*Player);
		}
	}
}

bool UKochDirectorSubsystem::PickRetreatLocation(const APawn& Player)
{
	const AKochHunter* Current = Hunter.Get();
	const FVector Origin = Current ? Current->GetActorLocation() : Player.GetActorLocation();
	// away from the player: search around a point beyond the hunter, on the far side
	const FVector Away = (Origin - Player.GetActorLocation()).GetSafeNormal2D();
	const FVector Center = Player.GetActorLocation() + Away * 4000.0f;
	return FindHiddenPoint(Player, Center, 0.0f, 1500.0f, RetreatLocation)
		|| FindHiddenPoint(Player, Player.GetActorLocation(), KochDirSpawnMin, KochDirSpawnMax, RetreatLocation);
}

bool UKochDirectorSubsystem::FindHiddenPoint(const APawn& Player, const FVector& Origin, float MinDistance, float MaxDistance, FVector& OutPoint) const
{
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochDirectorHidden), false, &Player);
	const FVector Eye = Player.GetPawnViewLocation();
	auto IsGood = [&](const FVector& Feet)
	{
		// far enough, and hidden: a wall between the player's eyes and a head standing there
		return FVector::Dist2D(Feet, Player.GetActorLocation()) >= MinDistance
			&& GetWorld()->LineTraceTestByChannel(Eye, Feet + FVector(0.0, 0.0, 170.0), ECC_Visibility, Params);
	};
	for (int32 Try = 0; Nav && Try < 12; ++Try)
	{
		FNavLocation Candidate;
		if (Nav->GetRandomReachablePointInRadius(Origin, MaxDistance, Candidate) && IsGood(Candidate.Location))
		{
			OutPoint = Candidate.Location;
			return true;
		}
	}
	// no navmesh there yet (it is built only around invokers): walkable ground from a trace; the spawned enemy's own
	// invoker builds the navmesh under him
	FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(KochDirectorGround), false, &Player);
	const double PlayerFeet = Player.GetActorLocation().Z - Player.GetSimpleCollisionHalfHeight();
	for (int32 Try = 0; Try < 12; ++Try)
	{
		const FVector2D Offset = FMath::RandPointInCircle(MaxDistance);
		const FVector Probe(Origin.X + Offset.X, Origin.Y + Offset.Y, Origin.Z);
		FHitResult Floor;
		if (GetWorld()->LineTraceSingleByChannel(Floor, Probe + FVector(0.0, 0.0, 600.0), Probe - FVector(0.0, 0.0, 900.0), ECC_Visibility, GroundParams)
			&& Floor.ImpactNormal.Z > 0.8f && IsGood(Floor.ImpactPoint)
			&& FMath::Abs(Floor.ImpactPoint.Z - PlayerFeet) < 220.0 // a roof has open sky too, but no way down
			// open sky above: not inside a building (the trace may start under a roof)
			&& !GetWorld()->LineTraceTestByChannel(Floor.ImpactPoint + FVector(0.0, 0.0, 100.0), Floor.ImpactPoint + FVector(0.0, 0.0, 2500.0), ECC_Visibility, GroundParams))
		{
			OutPoint = Floor.ImpactPoint;
			return true;
		}
	}
	return false;
}

bool UKochDirectorSubsystem::SpawnHunter(const APawn& Player)
{
	UClass* HunterClass = TSoftClassPtr<AKochHunter>(FSoftObjectPath(KochHunterClassPath)).LoadSynchronous();
	if (!HunterClass)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Director: no hunter Blueprint at %s (run Scripts/Unreal/ai/setup_hunter.py)."), KochHunterClassPath);
		bHunterSpawned = true; // don't retry every update
		return false;
	}
	FVector Feet;
	if (!FindHiddenPoint(Player, Player.GetActorLocation(), KochDirSpawnMin, KochDirSpawnMax, Feet))
	{
		return false; // try again next update (the navmesh near him may still be building)
	}
	const float HalfHeight = HunterClass->GetDefaultObject<AKochHunter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	const FRotator Facing(0.0, (Player.GetActorLocation() - Feet).Rotation().Yaw, 0.0);
	AKochHunter* NewHunter = GetWorld()->SpawnActor<AKochHunter>(HunterClass, Feet + FVector(0.0, 0.0, HalfHeight + 5.0), Facing, Params);
	if (!NewHunter)
	{
		return false;
	}
	if (!NewHunter->GetController())
	{
		NewHunter->SpawnDefaultController();
	}
	Hunter = NewHunter;
	bHunterSpawned = true;
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->NotifyStoryEvent(TEXT("Hunter.Released")); // PA / radio line
	}
	UE_LOG(LogKochSimulator, Display, TEXT("Director: hunter released %.0f m from the player."), FVector::Dist(Feet, Player.GetActorLocation()) / 100.0);
	return true;
}

void UKochDirectorSubsystem::UpdateHunter(const APawn& Player, double Now)
{
	if (CVarKochHunter.GetValueOnGameThread() == 0)
	{
		return;
	}
	if (!bHunterSpawned)
	{
		if (HunterDueTime >= 0.0 && Now >= HunterDueTime && !UKochCinematicSubsystem::IsCinematicPlaying(this) && Pacing != EKochPacing::Relax)
		{
			SpawnHunter(Player);
		}
		return;
	}
	const AKochHunter* Current = Hunter.Get();
	if (!Current)
	{
		return;
	}

	// menace: rises while he is close and sees the player, falls otherwise
	const bool bClose = FVector::Dist(Current->GetActorLocation(), Player.GetActorLocation()) < KochDirMenaceRange;
	Menace = FMath::Clamp(Menace + (bClose && Current->IsHunting() ? KochDirMenaceRise : -KochDirMenaceFall) * KochDirUpdate, 0.0f, 1.0f);
	if (Menace >= 1.0f && !bRetreating)
	{
		BeginRetreat(Now, 40.0f, 70.0f); // backstage: give the player a break
	}
	if (bRetreating && Now >= RetreatUntil && Pacing != EKochPacing::Relax && !UKochCinematicSubsystem::IsCinematicPlaying(this))
	{
		bRetreating = false;
		Menace = 0.0f;
		NextHintTime = 0.0;
	}

	// area hint: near the player, never on him; refreshed slowly so the search feels like a search
	if (!bRetreating && Now >= NextHintTime)
	{
		NextHintTime = Now + KochDirHintInterval;
		const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
		FNavLocation NavHint;
		if (Nav && Nav->GetRandomReachablePointInRadius(Player.GetActorLocation(), KochDirHintRadius, NavHint))
		{
			HunterHint = NavHint.Location;
			bHasHint = true;
		}
	}
}

////////////////////////////////////////////////////////////////////
// Left 4 Dead population: hordes, specials, finale



int32 UKochDirectorSubsystem::HordeSize() const
{
	switch (UKochDifficultySubsystem::GetCurrent(this))
	{
	case EKochDifficulty::Easy: return 4;
	case EKochDifficulty::Hard: return 8;
	default: return 6;
	}
}

int32 UKochDirectorSubsystem::CountAlive(bool bSpecials) const
{
	int32 Count = 0;
	for (const FDirectorSpawn& Entry : Spawned)
	{
		const AKochEnemyCharacter* Enemy = Entry.Enemy.Get();
		if (Enemy && Enemy->IsAlive() && Entry.bSpecial == bSpecials)
		{
			++Count;
		}
	}
	return Count;
}

int32 UKochDirectorSubsystem::CombatAIAlive() const
{
	const UKochPopulationSubsystem* Population = UKochPopulationSubsystem::Get(this);
	return GetSpawnedAlive() + (Population ? Population->GetActiveGuardCount() : 0);
}

int32 UKochDirectorSubsystem::GetSpawnedAlive() const
{
	return CountAlive(false) + CountAlive(true);
}

bool UKochDirectorSubsystem::CanSpawnNow() const
{
	return bCampaign && !bBossFight && CVarKochHordes.GetValueOnGameThread() != 0
		&& !UKochCinematicSubsystem::IsCinematicPlaying(this) && !UKochPopulationSubsystem::IsPlayerShielded(this);
}

AKochEnemyCharacter* UKochDirectorSubsystem::SpawnHunting(UClass* Class, const APawn& Player, float MinDistance, float MaxDistance)
{
	if (!Class)
	{
		return nullptr;
	}
	// ahead of the player when the route is known: hordes come from where he is going, as in L4D
	FVector Origin = Player.GetActorLocation();
	FVector Waypoint;
	if (UKochCheckpointSubsystem* Checkpoints = UKochCheckpointSubsystem::Get(this); Checkpoints && Checkpoints->GetNextWaypoint(Waypoint))
	{
		Origin += (Waypoint - Origin).GetSafeNormal2D() * FMath::Min(1500.0f, static_cast<float>(FVector::Dist2D(Waypoint, Origin)));
	}
	FVector Feet;
	if (!FindHiddenPoint(Player, Origin, MinDistance, MaxDistance, Feet)
		&& !FindHiddenPoint(Player, Player.GetActorLocation(), MinDistance, MaxDistance, Feet))
	{
		return nullptr;
	}
	const AKochEnemyCharacter* Defaults = Class->GetDefaultObject<AKochEnemyCharacter>();
	const float HalfHeight = Defaults->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	const FRotator Facing(0.0, (Player.GetActorLocation() - Feet).Rotation().Yaw, 0.0);
	AKochEnemyCharacter* Enemy = GetWorld()->SpawnActor<AKochEnemyCharacter>(Class, Feet + FVector(0.0, 0.0, HalfHeight + 5.0), Facing, Params);
	if (!Enemy)
	{
		return nullptr;
	}
	if (!Enemy->GetController())
	{
		Enemy->SpawnDefaultController();
	}
	Enemy->ApplyCrowdOptimizations();
	Enemy->Tags.AddUnique(FName("KochDirector"));
	KochNavigation::AddInvoker(*Enemy, 2500.0f);
	if (UKochAwarenessComponent* Senses = Enemy->GetAwareness())
	{
		// lockdown reinforcements are told where he is: they hunt, they do not patrol
		Senses->ReceiveCallout(const_cast<APawn*>(&Player), Player.GetActorLocation(), Player.GetVelocity(), GetWorld()->GetTimeSeconds());
	}
	return Enemy;
}

int32 UKochDirectorSubsystem::SpawnHorde(const APawn& Player, int32 Count)
{
	const int32 Room = FMath::Max(0, CVarKochDirectorMaxAlive.GetValueOnGameThread() - CombatAIAlive());
	Count = FMath::Min(Count, Room);
	int32 Made = 0;
	const double Now = GetWorld()->GetTimeSeconds();
	for (int32 i = 0; i < Count; ++i)
	{
		UClass* Class = TSoftClassPtr<AKochEnemyCharacter>(FSoftObjectPath(KochHordeClassPaths[FMath::RandRange(0, UE_ARRAY_COUNT(KochHordeClassPaths) - 1)])).LoadSynchronous();
		if (AKochEnemyCharacter* Enemy = SpawnHunting(Class, Player, KochHordeMinDistance, KochHordeMaxDistance))
		{
			Spawned.Add({ Enemy, Now, false });
			++Made;
		}
	}
	if (Made > 0)
	{
		if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
		{
			Narrative->NotifyStoryEvent(TEXT("Horde.Incoming")); // PA / radio line, music sting
		}
		UE_LOG(LogKochSimulator, Display, TEXT("Director: horde of %d sent."), Made);
	}
	return Made;
}

bool UKochDirectorSubsystem::SpawnSpecial(const APawn& Player)
{
	if (CountAlive(true) >= KochMaxSpecialsAlive || CombatAIAlive() >= CVarKochDirectorMaxAlive.GetValueOnGameThread())
	{
		return false;
	}
	float Total = 0.0f;
	for (const FKochSpecialEntry& Entry : KochSpecialClassPaths)
	{
		Total += Entry.Weight;
	}
	float Pick = FMath::FRand() * Total;
	const TCHAR* Path = KochSpecialClassPaths[0].Path;
	for (const FKochSpecialEntry& Entry : KochSpecialClassPaths)
	{
		Pick -= Entry.Weight;
		if (Pick <= 0.0f)
		{
			Path = Entry.Path;
			break;
		}
	}
	UClass* Class = TSoftClassPtr<AKochEnemyCharacter>(FSoftObjectPath(Path)).LoadSynchronous();
	if (!Class)
	{
		UE_LOG(LogKochSimulator, Log, TEXT("Director: special %s missing (run Scripts/Unreal/ai/setup_specials.py)."), Path);
		return false;
	}
	if (AKochEnemyCharacter* Enemy = SpawnHunting(Class, Player, KochHordeMinDistance * 0.8f, KochHordeMaxDistance))
	{
		Spawned.Add({ Enemy, GetWorld()->GetTimeSeconds(), true });
		UE_LOG(LogKochSimulator, Display, TEXT("Director: special %s sent."), *Enemy->GetName());
		return true;
	}
	return false;
}

void UKochDirectorSubsystem::CleanupStragglers(const APawn& Player, double Now)
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochDirectorStraggler), false, &Player);
	for (int32 i = Spawned.Num() - 1; i >= 0; --i)
	{
		AKochEnemyCharacter* Enemy = Spawned[i].Enemy.Get();
		if (!Enemy)
		{
			Spawned.RemoveAtSwap(i);
			continue;
		}
		if (!Enemy->IsAlive())
		{
			Spawned.RemoveAtSwap(i); // the body stays for the corpse system
			continue;
		}
		const bool bFar = FVector::Dist(Enemy->GetActorLocation(), Player.GetActorLocation()) > KochStragglerDistance;
		if (bFar && Now - Spawned[i].SpawnTime > KochStragglerAge
			&& GetWorld()->LineTraceTestByChannel(Player.GetPawnViewLocation(), Enemy->GetPawnViewLocation(), ECC_Visibility, Params))
		{
			if (AController* Brain = Enemy->GetController())
			{
				Brain->Destroy();
			}
			Enemy->Destroy();
			Spawned.RemoveAtSwap(i);
		}
	}
}

void UKochDirectorSubsystem::UpdatePopulation(const APawn& Player, double Now)
{
	CleanupStragglers(Player, Now);
	if (IsFinaleRunning())
	{
		UpdateFinale(Now);
	}
	if (!CanSpawnNow() || Pacing == EKochPacing::Relax || IsFinaleRunning())
	{
		return;
	}
	if (NextHordeTime <= 0.0)
	{
		NextHordeTime = Now + FMath::FRandRange(KochHordeIntervalMin * 0.5, KochHordeIntervalMax * 0.5);
		NextSpecialTime = Now + FMath::FRandRange(KochSpecialIntervalMin * 0.5, KochSpecialIntervalMax * 0.5);
	}
	// no new horde while the last one is still mostly alive: the player must be able to finish a fight
	if (Now >= NextHordeTime && CountAlive(false) <= HordeSize() / 2 && Pacing == EKochPacing::BuildUp)
	{
		SpawnHorde(Player, HordeSize());
		NextHordeTime = Now + FMath::FRandRange(KochHordeIntervalMin, KochHordeIntervalMax);
	}
	if (Now >= NextSpecialTime)
	{
		SpawnSpecial(Player);
		NextSpecialTime = Now + FMath::FRandRange(KochSpecialIntervalMin, KochSpecialIntervalMax);
	}
}

void UKochDirectorSubsystem::UpdateFinale(double Now)
{
	UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this);
	const APawn* Player = BoundPawn.Get();
	if (Now >= FinaleUntil)
	{
		FinaleUntil = -1.0;
		FinaleShownSeconds = -1;
		SetPacing(EKochPacing::Relax, Now);
		if (Narrative)
		{
			Narrative->SetObjective(NSLOCTEXT("KochDirector", "FinaleWon", "The doors are open. Get inside."));
			Narrative->NotifyStoryEvent(TEXT("Finale.Won"));
		}
		UE_LOG(LogKochSimulator, Display, TEXT("Director: finale held."));
		return;
	}
	// countdown on the objective line, refreshed every 5 s (no per-frame text)
	const int32 Left = FMath::CeilToInt((FinaleUntil - Now) / 5.0) * 5;
	if (Narrative && Left != FinaleShownSeconds)
	{
		FinaleShownSeconds = Left;
		Narrative->SetObjective(FText::Format(NSLOCTEXT("KochDirector", "FinaleHold", "Hold out until the doors open: {0} s"), FText::AsNumber(Left)));
	}
	if (!Player || UKochCinematicSubsystem::IsCinematicPlaying(this))
	{
		return;
	}
	if (Now >= NextFinaleWave)
	{
		SpawnHorde(*Player, HordeSize());
		NextFinaleWave = Now + KochFinaleWaveInterval;
	}
	if (Now >= NextFinaleSpecial)
	{
		SpawnSpecial(*Player);
		NextFinaleSpecial = Now + KochFinaleSpecialInterval;
	}
}

void UKochDirectorSubsystem::HandleRestored()
{
	// a Continue replays no story events: rebuild what they would have set
	const UKochSaveSubsystem* Save = UKochSaveSubsystem::Get(this);
	if (!Save)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (Save->HasFiredEvent(TEXT("Gate.Won")))
	{
		bCampaign = true;
		HunterDueTime = Now + KochDirHunterDelay;
	}
	// saved at the gazebos during the hold-out: it starts over (the exit only opens on "Finale.Won")
	if (Save->HasFiredEvent(TEXT("Finale.Start")) && !Save->HasFiredEvent(TEXT("Finale.Won")))
	{
		FinaleUntil = Now + KochFinaleLength();
		NextFinaleWave = Now + 6.0;
		NextFinaleSpecial = Now + 15.0;
		BeginRetreat(Now, KochFinaleLength() + 30.0f, KochFinaleLength() + 30.0f);
	}
	SetPacing(EKochPacing::Relax, Now);
	UE_LOG(LogKochSimulator, Display, TEXT("Director: state rebuilt from the save (campaign %d, finale %d)."), bCampaign ? 1 : 0, IsFinaleRunning() ? 1 : 0);
}