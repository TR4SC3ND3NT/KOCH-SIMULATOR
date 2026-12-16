// See KochAutoplaySubsystem.h.

#include "AI/KochAutoplaySubsystem.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "AI/KochDirectorSubsystem.h"
#include "AI/KochAwarenessComponent.h"
#include "AI/KochEnemyCharacter.h"
#include "AI/KochGateEncounter.h"
#include "AudioMixerBlueprintLibrary.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "UI/KochUISettings.h"
#include "Weapons/KochInventoryComponent.h"
#include "ShooterCharacter.h"
#include "ShooterWeapon.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	bool GKochAutoplayRequested = false;       // survives map loads (menu -> prologue)
	bool GKochAutoplaySwitchHandled = false;   // "-autoplay" acts once per process

#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<int32> CVarKochAutoplayGod(
		TEXT("koch.AutoplayGod"), 0,
		TEXT("1: autoplay runs with koch.God 1 and a fixed random seed, so a recorded run repeats."),
		ECVF_Default);

	TAutoConsoleVariable<FString> CVarKochAutoplayAudioDevice(
		TEXT("koch.AutoplayAudioDevice"), TEXT(""),
		TEXT("Part of an output device name (e.g. \"Realtek\"): the run plays there before recording. The audio clock is the device's, so an idle or ")
		TEXT("disconnected default device (a headset dongle) records slower than real time and the WAV drifts from the video."),
		ECVF_Default);

	TAutoConsoleVariable<int32> CVarKochAutoplayRecordAudio(
		TEXT("koch.AutoplayRecordAudio"), 0,
		TEXT("1: autoplay records the game's audio output and writes Saved/BouncedWavFiles/KochAutoplay.wav when it stops (for the run video)."),
		ECVF_Default);

	FAutoConsoleCommandWithWorldAndArgs KochAutoplayCommand(
		TEXT("koch.Autoplay"),
		TEXT("koch.Autoplay 1|0: plays the prologue by itself (video and perf runs). Starts when the prologue map is loaded."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			GKochAutoplayRequested = Args.Num() == 0 || FCString::Atoi(*Args[0]) != 0;
			if (UKochAutoplaySubsystem* Autoplay = UKochAutoplaySubsystem::Get(World))
			{
				if (GKochAutoplayRequested)
				{
					Autoplay->StartAutoplay();
				}
				else
				{
					Autoplay->StopAutoplay(TEXT("console"));
				}
			}
		}));
#endif

#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<int32> CVarKochAutoplayShowcase(
		TEXT("koch.AutoplayShowcase"), 0,
		TEXT("1: the showcase video run cuts ahead (alley fight -> boss -> garden finale) so the whole story fits one recording."),
		ECVF_Default);
#endif

	// showcase cut-aheads (one autoplay run per process; reset when autoplay starts)
	int32 GKochShowcaseStage = 0;          // 0 alley, 1 cut to the boss, 2 cut to the garden
	double GKochShowcaseStageTime = 0.0;
	double GKochShowcaseBossStart = -1.0;
	double GKochShowcaseBossDown = -1.0;
	double GKochShowcaseNextPush = 0.0;
	bool GKochShowcaseSkipHall = false;
	bool GKochShowcaseFinaleStarted = false;
	bool GKochShowcaseFinaleWon = false;
	constexpr double KochShowcaseAlleySeconds = 50.0;   // of campus fighting before the cut to the boss
	constexpr double KochShowcaseBossSeconds = 35.0;    // of boss fight before the run helps it along
	constexpr double KochShowcaseFallback = 150.0;      // s at a stage before forcing the next one
	const FName KochAutoplayBossStart(TEXT("Boss.Start"));
	const FName KochAutoplayBossDefeated(TEXT("Boss.Defeated"));
	const FName KochAutoplayBossTag(TEXT("KochBoss"));

	const FName KochAutoplayPrologueEnd(TEXT("Prologue.End"));
	const FName KochAutoplayHeadBone(TEXT("head"));
	const FName KochAutoplayChestBone(TEXT("spine_04"));
	constexpr float KochAutoplayNoZ = -1.0e6f;              // route point without a known floor height
	constexpr float KochAutoplayLookPitch = -4.0f;          // deg; calm walking view
	constexpr float KochAutoplayWalkInput = 0.5f;           // stick deflection: walking pace (CMC analog speed), quiet to AI hearing
	constexpr float KochAutoplayWalkTurnSpeed = 2.5f;       // RInterpTo speed for the look-ahead camera
	constexpr float KochAutoplayAimSpeed = 7.0f;            // RInterpTo speed when aiming
	constexpr float KochAutoplayLookAhead = 400.0f;         // cm; beyond this the next path corner is looked at
	constexpr float KochAutoplayArrive = 70.0f;             // cm at a route point
	constexpr float KochAutoplayCorner = 50.0f;             // cm at a path corner
	constexpr double KochAutoplayStuckTime = 2.0;           // s without progress = stuck
	constexpr float KochAutoplayStuckDistance = 40.0f;      // cm
	constexpr float KochAutoplayCombatRange = 3000.0f;      // cm
	constexpr double KochAutoplayMaxDuel = 20.0;            // s on one target before giving up on him
	constexpr double KochAutoplayIgnoreTime = 15.0;         // s
	constexpr float KochAutoplayViewCos = 0.17f;            // cos(80 deg): roughly on screen
	constexpr double KochAutoplayQuestionWait = 7.5;        // s of questioning before acting: last line (3 x 3.5 s) heard, well before the 5 s patience runs out
	constexpr double KochAutoplaySprayTime = 1.0;           // s
	constexpr float KochAutoplayKnifeRange = 110.0f;        // cm, 2D, inside the takedown reach
	constexpr double KochAutoplayEndWait = 10.0;            // s at the hall waiting for Prologue.End
}

UKochAutoplaySubsystem* UKochAutoplaySubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UKochAutoplaySubsystem>() : nullptr;
}

bool UKochAutoplaySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return Super::ShouldCreateSubsystem(Outer);
#endif
}

bool UKochAutoplaySubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UKochAutoplaySubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UKochAutoplaySubsystem, STATGROUP_Tickables);
}

namespace
{
	bool KochAutoplayIsPrologue(UWorld& World)
	{
		const FString MapPackage = UWorld::RemovePIEPrefix(World.GetOutermost()->GetName());
		return MapPackage == GetDefault<UKochUISettings>()->PrologueMap.GetLongPackageName() || TActorIterator<AKochGateEncounter>(&World);
	}
}

void UKochAutoplaySubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (!GKochAutoplaySwitchHandled && FParse::Param(FCommandLine::Get(), TEXT("autoplay")))
	{
		// "-autoplay": no menu, no intro card, straight into the prologue.
		GKochAutoplaySwitchHandled = true;
		GKochAutoplayRequested = true;
		if (IConsoleVariable* SkipIntro = IConsoleManager::Get().FindConsoleVariable(TEXT("koch.SkipIntro")))
		{
			SkipIntro->Set(1, ECVF_SetByCode);
		}
		if (!KochAutoplayIsPrologue(InWorld))
		{
			TWeakObjectPtr<UWorld> WeakWorld = &InWorld;
			InWorld.GetTimerManager().SetTimerForNextTick([WeakWorld]()
			{
				if (UWorld* World = WeakWorld.Get())
				{
					UGameplayStatics::OpenLevelBySoftObjectPtr(World, GetDefault<UKochUISettings>()->PrologueMap);
				}
			});
			return;
		}
	}

	if (UKochNarrativeSubsystem* Narrative = InWorld.GetSubsystem<UKochNarrativeSubsystem>())
	{
		Narrative->OnStoryEvent.AddUniqueDynamic(this, &UKochAutoplaySubsystem::HandleStoryEvent);
	}
	if (GKochAutoplayRequested)
	{
		StartAutoplay();
	}
}

void UKochAutoplaySubsystem::Deinitialize()
{
	StopAutoplay(TEXT("world ends")); // also writes the audio recording if one is running
	bRunning = false;
	Super::Deinitialize();
}

void UKochAutoplaySubsystem::StartAutoplay()
{
	UWorld* World = GetWorld();
	if (bRunning || !World)
	{
		return;
	}
	if (!KochAutoplayIsPrologue(*World))
	{
		UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: armed, starts when the prologue map is loaded."));
		return;
	}
#if !UE_BUILD_SHIPPING
	if (CVarKochAutoplayGod.GetValueOnGameThread() != 0)
	{
		if (IConsoleVariable* God = IConsoleManager::Get().FindConsoleVariable(TEXT("koch.God")))
		{
			God->Set(CVarKochAutoplayGod.GetValueOnGameThread() >= 2 ? 2 : 1, ECVF_SetByCode); // 2: hits land, never fatal
		}
		FMath::RandInit(20261210);
		FMath::SRandInit(20261210);
	}
#endif
	bRunning = true; // before the recording starts: StartAudioRecording only records a running autoplay
#if !UE_BUILD_SHIPPING
	if (CVarKochAutoplayRecordAudio.GetValueOnGameThread() != 0)
	{
		if (CVarKochAutoplayAudioDevice.GetValueOnGameThread().IsEmpty())
		{
			StartAudioRecording();
		}
		else
		{
			FOnAudioOutputDevicesObtained OnDevices;
			OnDevices.BindDynamic(this, &UKochAutoplaySubsystem::HandleAudioDevices);
			UAudioMixerBlueprintLibrary::GetAvailableAudioOutputDevices(World, OnDevices);
		}
	}
#endif
	bRunning = true;
	GKochShowcaseStage = 0;
	GKochShowcaseStageTime = 0.0;
	GKochShowcaseBossStart = -1.0;
	GKochShowcaseBossDown = -1.0;
	GKochShowcaseSkipHall = false;
	GKochShowcaseFinaleStarted = false;
	GKochShowcaseFinaleWon = false;
	Pawn.Reset(); // the first tick picks up the pawn and the starting step
	Step = EStep::Wait;
	UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: started."));
}

void UKochAutoplaySubsystem::StopAutoplay(const TCHAR* Reason)
{
	if (!bRunning)
	{
		return;
	}
	bRunning = false;
	if (AShooterCharacter* Player = Pawn.Get())
	{
		ReleaseInputs(*Player);
	}
	if (bRecordingAudio)
	{
		bRecordingAudio = false;
		UAudioMixerBlueprintLibrary::StopRecordingOutput(GetWorld(), EAudioRecordingExportType::WavFile, TEXT("KochAutoplay"), FString());
	}
	UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: stopped (%s)."), Reason);
}

void UKochAutoplaySubsystem::StartAudioRecording()
{
	if (bRunning && !bRecordingAudio)
	{
		UAudioMixerBlueprintLibrary::StartRecordingOutput(GetWorld(), 900.0f); // main output; the duration only sizes the buffer
		bRecordingAudio = true;
		UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: recording audio.")); // the video is synced to this line
	}
}

void UKochAutoplaySubsystem::HandleAudioDevices(const TArray<FAudioOutputDeviceInfo>& Devices)
{
#if !UE_BUILD_SHIPPING
	const FString Wanted = CVarKochAutoplayAudioDevice.GetValueOnGameThread();
	for (const FAudioOutputDeviceInfo& Device : Devices)
	{
		if (Device.Name.Contains(Wanted))
		{
			UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: audio output -> %s"), *Device.Name);
			FOnCompletedDeviceSwap OnSwapped;
			OnSwapped.BindDynamic(this, &UKochAutoplaySubsystem::HandleAudioDeviceSwapped);
			UAudioMixerBlueprintLibrary::SwapAudioOutputDevice(GetWorld(), Device.DeviceId, OnSwapped);
			return;
		}
	}
	UE_LOG(LogKochSimulator, Warning, TEXT("Autoplay: no audio output matches '%s'; recording on the current one."), *Wanted);
#endif
	StartAudioRecording();
}

void UKochAutoplaySubsystem::HandleAudioDeviceSwapped(const FSwapAudioOutputResult& Result)
{
	UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: audio device swap %s."),
		Result.Result == ESwapAudioOutputDeviceResultState::Success ? TEXT("done") : TEXT("failed, recording on the current device"));
	StartAudioRecording();
}

void UKochAutoplaySubsystem::HandleStoryEvent(FName EventName)
{
	if (const UWorld* World = GetWorld())
	{
		if (EventName == KochAutoplayBossStart && GKochShowcaseBossStart < 0.0)
		{
			GKochShowcaseBossStart = World->GetTimeSeconds();
		}
		else if (EventName == KochAutoplayBossDefeated && GKochShowcaseBossDown < 0.0)
		{
			GKochShowcaseBossDown = World->GetTimeSeconds();
		}
		else if (EventName == TEXT("Finale.Start"))
		{
			GKochShowcaseFinaleStarted = true;
		}
		else if (EventName == TEXT("Finale.Won"))
		{
			GKochShowcaseFinaleWon = true;
		}
	}
	if (EventName == KochAutoplayPrologueEnd)
	{
		GKochAutoplayRequested = false;
		StopAutoplay(TEXT("Prologue.End"));
	}
}

////////////////////////////////////////////////////////////////////
// Steps

void UKochAutoplaySubsystem::SetStep(EStep NewStep)
{
	static const TCHAR* Names[] = { TEXT("Wait"), TEXT("Street"), TEXT("Turnstile"), TEXT("Questions"), TEXT("Spray"), TEXT("Knife"),
		TEXT("ThroughGate"), TEXT("DrawRifle"), TEXT("Campus"), TEXT("Done") };
	Step = NewStep;
	StepStartTime = GetWorld()->GetTimeSeconds();
	bStepAction = false;
	QuestioningSeenTime = -1.0;
	UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: %s"), Names[static_cast<int32>(NewStep)]);
}

void UKochAutoplaySubsystem::Restart(AShooterCharacter& Player)
{
	Pawn = &Player;
	Target.Reset();
	bFiring = false;
	if (!Encounter.IsValid())
	{
		TActorIterator<AKochGateEncounter> It(GetWorld());
		Encounter = It ? *It : nullptr;
	}
	const FVector Location = Player.GetActorLocation();
	const AKochGateEncounter* Gate = Encounter.Get();
	const bool bGateWon = !Gate || Gate->GetEncounterState() == EKochGateState::Won;

	// Routes run north (towards -Y); points behind the pawn are skipped, so a respawn picks up where it fits.
	const auto AddAhead = [&Location](TArray<FKochAutoplayPoint>& Out, const FVector& Point, bool bGlance)
	{
		if (Point.Y < Location.Y - 50.0)
		{
			Out.Add({ Point, bGlance });
		}
	};
	TArray<FKochAutoplayPoint> Points;
	if (!bGateWon)
	{
		// Scripts/Unreal/render_cp1_walk.py ROUTE: bus stop -> curb (glance right, left) -> zebra -> under the canopy
		AddAhead(Points, FVector(15500.0, 13050.0, KochAutoplayNoZ), false);
		AddAhead(Points, FVector(15485.0, 12520.0, KochAutoplayNoZ), true);
		AddAhead(Points, FVector(15430.0, 11090.0, KochAutoplayNoZ), false);
		AddAhead(Points, FVector(15560.0, 10900.0, KochAutoplayNoZ), false);
		AddAhead(Points, FVector(15600.0, 10680.0, KochAutoplayNoZ), false);
		SetRoute(MoveTemp(Points), true);
		SetStep(EStep::Street);
		return;
	}
	if (Location.Y > 9400.0)
	{
		SetStep(EStep::ThroughGate); // still on the street side: through the open turnstile first (it calls Restart again)
		return;
	}
	AddAhead(Points, FVector(15650.0, 8300.0, KochAutoplayNoZ), false);   // alley
	AddAhead(Points, FVector(15650.0, 6800.0, KochAutoplayNoZ), false);
	AddAhead(Points, FVector(16000.0, 2500.0, 535.0), false);             // yard
	if (!GKochShowcaseSkipHall)
	{
		AddAhead(Points, FVector(19100.0, -700.0, 640.0), false);         // Block C hall
	}
	// the garden chapter (Scripts/Unreal/ai/setup_campaign.py) runs back south-west: added unfiltered after the hall,
	// skipping the points behind a respawn further along it
	const bool bPastHall = Location.X < 17000.0 && Location.Y < 3200.0 && Location.Y > -500.0;
	if (!bPastHall)
	{
		Points.Add({ FVector(16000.0, 2300.0, 535.0), false });              // back through the yard
	}
	if (!bPastHall || Location.X > 13300.0)
	{
		Points.Add({ FVector(13300.0, 2300.0, 535.0), false });              // the gazebos: the hold-out
	}
	Points.Add({ FVector(10200.0, 2300.0, 535.0), false });                  // the west exit (opens after the hold-out)
	SetRoute(MoveTemp(Points), true);
	SetStep(EStep::DrawRifle);
}

void UKochAutoplaySubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* World = GetWorld();
	AShooterCharacter* Player = Cast<AShooterCharacter>(UGameplayStatics::GetPlayerPawn(World, 0));
	if (!Player || !Player->GetController() || Player->IsDead())
	{
		return; // dead or not spawned yet: the respawned pawn is picked up below
	}
	// a cutscene moves and hides the player (the opening ends inside the gate): wait, then plan from where he stands
	static bool bKochAutoplayInCinematic = false;
	if (UKochCinematicSubsystem::IsCinematicPlaying(World))
	{
		bKochAutoplayInCinematic = true;
		return;
	}
	if (bKochAutoplayInCinematic)
	{
		bKochAutoplayInCinematic = false;
		Restart(*Player);
	}
	if (Player != Pawn.Get())
	{
		UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: new player pawn, resuming."));
		Restart(*Player);
	}
	const double Now = World->GetTimeSeconds();
	const double InStep = Now - StepStartTime;
#if !UE_BUILD_SHIPPING
	if (CVarKochAutoplayShowcase.GetValueOnGameThread() != 0 && UpdateShowcase(*Player, DeltaTime, Now, InStep))
	{
		return;
	}
#endif
	AKochGateEncounter* Gate = Encounter.Get();
	AKochEnemyCharacter* Guard = Gate ? Gate->GetGuard() : nullptr;
	UKochInventoryComponent* Inventory = Player->GetInventory();

	switch (Step)
	{
	case EStep::Street:
		if (FollowRoute(*Player, DeltaTime))
		{
			const FVector Lane = Gate ? Gate->GetActorTransform().TransformPosition(FVector(0.0, 120.0, 0.0)) : FVector(15625.0, 9850.0, KochAutoplayNoZ);
			SetRoute({ { Lane, false } }, true);
			SetStep(EStep::Turnstile);
		}
		break;

	case EStep::Turnstile:
		if (FollowRoute(*Player, DeltaTime))
		{
			SetStep(EStep::Questions);
		}
		break;

	case EStep::Questions:
	{
		const EKochGateState GateState = Gate ? Gate->GetEncounterState() : EKochGateState::Won;
		if (Guard && Guard->IsAlive())
		{
			AimAt(*Player, BodyPoint(*Guard, KochAutoplayChestBone, 130.0f), KochAutoplayWalkTurnSpeed, DeltaTime); // keep him in frame
		}
		if (GateState == EKochGateState::Questioning && QuestioningSeenTime < 0.0)
		{
			QuestioningSeenTime = Now;
		}
		if (GateState == EKochGateState::Won)
		{
			SetRoute({}, false);
			SetStep(EStep::ThroughGate);
		}
		else if (GateState == EKochGateState::Failed || (QuestioningSeenTime >= 0.0 && Now - QuestioningSeenTime >= KochAutoplayQuestionWait))
		{
			SetStep(EStep::Spray);
		}
		else if (GateState == EKochGateState::Idle && InStep > 4.0 && Gate)
		{
			// The lane trigger was missed: step closer to the turnstile.
			SetRoute({ { Gate->GetActorTransform().TransformPosition(FVector(0.0, 60.0, 0.0)), false } }, false);
			SetStep(EStep::Turnstile);
		}
		break;
	}

	case EStep::Spray:
		if (!bStepAction && Inventory)
		{
			bStepAction = true;
			Inventory->SelectSlot(EKochItemSlot::Tool);
		}
		if (!Guard || !Guard->IsAlive())
		{
			SetStep(EStep::ThroughGate);
			break;
		}
		{
			const float Error = AimAt(*Player, BodyPoint(*Guard, KochAutoplayHeadBone, 165.0f), KochAutoplayAimSpeed, DeltaTime);
			if (!bFiring && HandsReady(*Player, false) && Error < 4.0f)
			{
				Player->DoStartFiring();
				bFiring = true;
				BurstUntil = Now + KochAutoplaySprayTime;
			}
			if (bFiring && Now >= BurstUntil)
			{
				Player->DoStopFiring();
				bFiring = false;
				SetStep(EStep::Knife);
			}
			else if (!bFiring && InStep > 6.0)
			{
				UE_LOG(LogKochSimulator, Warning, TEXT("Autoplay: pepper spray never came up; going for the knife."));
				SetStep(EStep::Knife);
			}
		}
		break;

	case EStep::Knife:
		if (!bStepAction && Inventory)
		{
			bStepAction = true;
			NextBurstTime = 0.0;
			Inventory->SelectSlot(EKochItemSlot::Melee);
		}
		if (bFiring)
		{
			Player->DoStopFiring(); // one press per stab
			bFiring = false;
		}
		if (!Guard || !Guard->IsAlive())
		{
			if (InStep > 1.5)
			{
				SetStep(EStep::ThroughGate);
			}
			break;
		}
		if (InStep > 10.0)
		{
			UE_LOG(LogKochSimulator, Warning, TEXT("Autoplay: takedown did not happen; moving on."));
			SetStep(EStep::ThroughGate);
			break;
		}
		{
			const FVector ToGuard = Guard->GetActorLocation() - Player->GetActorLocation();
			if (ToGuard.Size2D() > KochAutoplayKnifeRange)
			{
				const FVector Dir = ToGuard.GetSafeNormal2D();
				Player->DoMove(KochAutoplayWalkInput * FVector::DotProduct(Dir, Player->GetActorRightVector()),
					KochAutoplayWalkInput * FVector::DotProduct(Dir, Player->GetActorForwardVector()));
			}
			const float Error = AimAt(*Player, BodyPoint(*Guard, KochAutoplayChestBone, 110.0f), KochAutoplayAimSpeed, DeltaTime);
			if (HandsReady(*Player, false) && Error < 8.0f && ToGuard.Size2D() < KochAutoplayKnifeRange + 40.0f && Now >= NextBurstTime)
			{
				Player->DoStartFiring();
				bFiring = true;
				NextBurstTime = Now + 0.8;
			}
		}
		break;

	case EStep::ThroughGate:
		if (!bStepAction)
		{
			bStepAction = true;
			TArray<FKochAutoplayPoint> Points;
			if (Gate)
			{
				Points.Add({ Gate->GetActorTransform().TransformPosition(FVector(0.0, 100.0, 0.0)), false });
				Points.Add({ Gate->GetActorTransform().TransformPosition(FVector(0.0, -150.0, 0.0)), false });
			}
			Points.Add({ FVector(15625.0, 9250.0, KochAutoplayNoZ), false }); // inside-gate checkpoint
			SetRoute(MoveTemp(Points), false); // straight: the navmesh may still see the turnstile as closed
		}
		if (FollowRoute(*Player, DeltaTime))
		{
			Restart(*Player); // campus route from here, rifle first
		}
		break;

	case EStep::DrawRifle:
		if (!bStepAction && Inventory)
		{
			bStepAction = true;
			Inventory->SelectSlot(EKochItemSlot::Primary);
		}
		if (HandsReady(*Player, true) || InStep > 8.0)
		{
			SetStep(EStep::Campus);
		}
		break;

	case EStep::Campus:
		if (!UpdateCombat(*Player, DeltaTime) && FollowRoute(*Player, DeltaTime))
		{
			SetStep(EStep::Done);
		}
		break;

	case EStep::Done:
	{
		// a hold-out keeps the exit shut: stand and fight until the doors open ("Finale.Won" ends the run)
		UpdateCombat(*Player, DeltaTime);
		const UKochDirectorSubsystem* Director = UKochDirectorSubsystem::Get(World);
		if ((Director && Director->IsFinaleRunning()) || UKochCinematicSubsystem::IsCinematicPlaying(World))
		{
			StepStartTime = Now; // the wait for the end starts again after it
			break;
		}
	}
		if (InStep > KochAutoplayEndWait)
		{
			StopAutoplay(TEXT("hall reached, no Prologue.End"));
		}
		break;

	default:
		break;
	}
}

////////////////////////////////////////////////////////////////////
// Showcase video: cut ahead so the run reaches the boss, the finale and the outro in one recording

bool UKochAutoplaySubsystem::UpdateShowcase(AShooterCharacter& Player, float DeltaTime, double Now, double InStep)
{
	UWorld* World = GetWorld();
	if (GKochShowcaseStage == 0)
	{
		if (Step != EStep::Campus || InStep < KochShowcaseAlleySeconds)
		{
			return false;
		}
		// cut to the yard, just south of the boss arena (trigger 15700..16900 x 1200..2400); the walk north starts the boss
		GKochShowcaseStage = 1;
		GKochShowcaseStageTime = Now;
		GKochShowcaseSkipHall = true;
		FVector Spot(16000.0, 3350.0, 535.0);
		FHitResult Floor;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(KochShowcaseFloor), false, &Player);
		if (World->LineTraceSingleByChannel(Floor, FVector(Spot.X, Spot.Y, 2500.0), FVector(Spot.X, Spot.Y, -500.0), ECC_Visibility, Params))
		{
			Spot.Z = Floor.ImpactPoint.Z;
		}
		Spot.Z += Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.0;
		const FRotator Facing(0.0, -90.0, 0.0); // north, towards the arena
		ReleaseInputs(Player);
		Player.TeleportTo(Spot, Facing);
		if (AController* Controller = Player.GetController())
		{
			Controller->SetControlRotation(Facing);
		}
		if (APlayerController* PC = Cast<APlayerController>(Player.GetController()); PC && PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->StartCameraFade(1.0f, 0.0f, 0.8f, FLinearColor::Black);
		}
		UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: showcase cut to the boss arena."));
		Restart(Player);
		return true;
	}

	if (GKochShowcaseStage == 1 && GKochShowcaseBossStart >= 0.0 && GKochShowcaseBossDown < 0.0)
	{
		AKochEnemyCharacter* Boss = nullptr;
		for (TActorIterator<AKochEnemyCharacter> It(World); It; ++It)
		{
			if (It->ActorHasTag(KochAutoplayBossTag) && It->IsAlive())
			{
				Boss = *It;
				break;
			}
		}
		if (Boss)
		{
			// fight him where he stands: the route on would reach the gazebos and start the finale mid-fight
			UpdateCombat(Player, DeltaTime);
			const double Fight = Now - GKochShowcaseBossStart;
			if (Fight > KochShowcaseBossSeconds && Now >= GKochShowcaseNextPush)
			{
				// the run's own rifle is slow against his shield: keep the video moving
				GKochShowcaseNextPush = Now + 1.0;
				UGameplayStatics::ApplyDamage(Boss, Fight > 80.0 ? 100000.0f : 450.0f, Player.GetController(), &Player, nullptr);
			}
			return true;
		}
	}
	if (GKochShowcaseStage == 1 && (GKochShowcaseBossDown >= 0.0 || Now - GKochShowcaseStageTime > KochShowcaseFallback))
	{
		GKochShowcaseStage = 2; // the garden is next door: the route already runs to the gazebos and the exit
		GKochShowcaseStageTime = Now;
		UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: showcase on to the garden."));
		Restart(Player);
		return true;
	}

	// at the end of the route: make sure the hold-out runs and the exit ends the prologue
	if (GKochShowcaseStage == 2 && Step == EStep::Done)
	{
		UKochNarrativeSubsystem* Narrative = World->GetSubsystem<UKochNarrativeSubsystem>();
		const UKochDirectorSubsystem* Director = UKochDirectorSubsystem::Get(World);
		const bool bFinaleRunning = Director && Director->IsFinaleRunning();
		if (Narrative && !bFinaleRunning && !UKochCinematicSubsystem::IsCinematicPlaying(World))
		{
			if (!GKochShowcaseFinaleStarted && InStep > 3.0)
			{
				Narrative->NotifyStoryEvent(TEXT("Finale.Start"));
			}
			else if (GKochShowcaseFinaleWon && InStep > 6.0)
			{
				Narrative->NotifyStoryEvent(KochAutoplayPrologueEnd);
				return true;
			}
		}
	}
	return false;
}

////////////////////////////////////////////////////////////////////
// Walking

void UKochAutoplaySubsystem::SetRoute(TArray<FKochAutoplayPoint>&& Points, bool bUseNav)
{
	Route = MoveTemp(Points);
	RouteIndex = 0;
	bRouteUsesNav = bUseNav;
	LegPath.Reset();
	LegIndex = 0;
	StuckCount = 0;
	StuckCheckTime = GetWorld()->GetTimeSeconds();
	GlancePhase = 0;
}

void UKochAutoplaySubsystem::BuildLegPath(const AShooterCharacter& Player)
{
	const FVector Feet = Player.GetActorLocation() - FVector(0.0, 0.0, Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	FVector Goal = Route[RouteIndex].Location;
	if (Goal.Z <= KochAutoplayNoZ)
	{
		Goal.Z = Feet.Z;
	}
	LegPath.Reset();
	LegIndex = 0;
	if (bRouteUsesNav)
	{
		const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), Feet, Goal, const_cast<AShooterCharacter*>(&Player));
		if (Path && Path->IsValid() && Path->PathPoints.Num() >= 2)
		{
			LegPath.Append(Path->PathPoints.GetData() + 1, Path->PathPoints.Num() - 1);
			if (Path->IsPartial())
			{
				LegPath.Add(Goal); // the rest in a straight line
			}
		}
	}
	if (LegPath.IsEmpty())
	{
		LegPath.Add(Goal); // no navmesh (yet): straight line
	}
}

bool UKochAutoplaySubsystem::FollowRoute(AShooterCharacter& Player, float DeltaTime)
{
	if (RouteIndex >= Route.Num())
	{
		return true;
	}
	const double Now = GetWorld()->GetTimeSeconds();

	// Glance right, then left (curb), standing still.
	if (GlancePhase > 0)
	{
		const float BaseYaw = -90.0f; // the route faces north here
		TurnTowards(Player, FRotator(KochAutoplayLookPitch, BaseYaw + (GlancePhase == 1 ? 35.0f : -35.0f), 0.0f), 3.0f, DeltaTime);
		if (Now >= GlanceUntil)
		{
			if (GlancePhase == 1)
			{
				GlancePhase = 2;
				GlanceUntil = Now + 1.0;
			}
			else
			{
				GlancePhase = 0;
				++RouteIndex;
				LegPath.Reset();
			}
		}
		return false;
	}

	const FVector Feet = Player.GetActorLocation() - FVector(0.0, 0.0, Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (LegPath.IsEmpty())
	{
		BuildLegPath(Player);
		StuckCheckLocation = Feet;
		StuckCheckTime = Now;
	}
	const bool bLastCorner = LegIndex == LegPath.Num() - 1;
	if (FVector::Dist2D(Feet, LegPath[LegIndex]) < (bLastCorner ? KochAutoplayArrive : KochAutoplayCorner))
	{
		if (!bLastCorner)
		{
			++LegIndex;
		}
		else
		{
			StuckCount = 0;
			if (Route[RouteIndex].bGlance)
			{
				GlancePhase = 1;
				GlanceUntil = Now + 1.0;
				return false;
			}
			++RouteIndex;
			LegPath.Reset();
			return RouteIndex >= Route.Num();
		}
	}

	// Stuck (kerb, prop, a body): re-path; jump the second time.
	if (Now - StuckCheckTime > KochAutoplayStuckTime)
	{
		if (FVector::Dist2D(Feet, StuckCheckLocation) < KochAutoplayStuckDistance)
		{
			++StuckCount;
			UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: stuck at %s, re-path (%d)."), *Feet.ToCompactString(), StuckCount);
			if (StuckCount % 2 == 0)
			{
				Player.DoJumpStart();
				Player.DoJumpEnd();
			}
			BuildLegPath(Player);
		}
		StuckCheckLocation = Feet;
		StuckCheckTime = Now;
	}

	const FVector Next = LegPath[LegIndex];
	const FVector Dir = (Next - Feet).GetSafeNormal2D();
	Player.DoMove(KochAutoplayWalkInput * FVector::DotProduct(Dir, Player.GetActorRightVector()),
		KochAutoplayWalkInput * FVector::DotProduct(Dir, Player.GetActorForwardVector()));

	// Calm look-ahead: the next corner once this one is close.
	FVector LookPoint = Next;
	if (FVector::Dist2D(Feet, Next) < KochAutoplayLookAhead && LegIndex + 1 < LegPath.Num())
	{
		LookPoint = LegPath[LegIndex + 1];
	}
	else if (FVector::Dist2D(Feet, Next) < KochAutoplayLookAhead && RouteIndex + 1 < Route.Num())
	{
		LookPoint = Route[RouteIndex + 1].Location;
	}
	const float Yaw = (LookPoint - Feet).GetSafeNormal2D().Rotation().Yaw;
	TurnTowards(Player, FRotator(KochAutoplayLookPitch, Yaw, 0.0f), KochAutoplayWalkTurnSpeed, DeltaTime);
	return false;
}

void UKochAutoplaySubsystem::TurnTowards(AShooterCharacter& Player, const FRotator& Desired, float Speed, float DeltaTime) const
{
	if (AController* Controller = Player.GetController())
	{
		const FRotator Current = Controller->GetControlRotation();
		Controller->SetControlRotation(FMath::RInterpTo(Current, Desired, DeltaTime, Speed));
	}
}

float UKochAutoplaySubsystem::AimAt(AShooterCharacter& Player, const FVector& Point, float Speed, float DeltaTime) const
{
	const FVector Eye = Player.GetPawnViewLocation();
	const FVector ToPoint = (Point - Eye).GetSafeNormal();
	TurnTowards(Player, ToPoint.Rotation(), Speed, DeltaTime);
	const FVector View = Player.GetController() ? Player.GetController()->GetControlRotation().Vector() : Player.GetActorForwardVector();
	return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(View, ToPoint), -1.0f, 1.0f)));
}

void UKochAutoplaySubsystem::ReleaseInputs(AShooterCharacter& Player)
{
	if (bFiring)
	{
		Player.DoStopFiring();
		bFiring = false;
	}
}

bool UKochAutoplaySubsystem::HandsReady(const AShooterCharacter& Player, bool bWantWeapon) const
{
	const UKochInventoryComponent* Inventory = Player.GetInventory();
	return Inventory && Inventory->GetHandsState() == EKochHandsState::Ready
		&& (bWantWeapon ? Inventory->GetHeldWeapon() != nullptr : Inventory->GetHeldItem() != nullptr);
}

FVector UKochAutoplaySubsystem::BodyPoint(const AKochEnemyCharacter& Enemy, FName Bone, float FallbackHeight)
{
	const USkeletalMeshComponent* Body = Enemy.GetMesh();
	if (Body && Body->DoesSocketExist(Bone))
	{
		return Body->GetSocketLocation(Bone);
	}
	const float HalfHeight = Enemy.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	return Enemy.GetActorLocation() + FVector(0.0, 0.0, FallbackHeight - HalfHeight);
}

////////////////////////////////////////////////////////////////////
// Combat

AKochEnemyCharacter* UKochAutoplaySubsystem::FindTarget(const AShooterCharacter& Player) const
{
	UWorld* World = GetWorld();
	const FVector Eye = Player.GetPawnViewLocation();
	const FVector View = Player.GetController() ? Player.GetController()->GetControlRotation().Vector() : Player.GetActorForwardVector();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochAutoplaySight), false, &Player);

	AKochEnemyCharacter* Best = nullptr;
	float BestDistance = KochAutoplayCombatRange;
	for (TActorIterator<AKochEnemyCharacter> It(World); It; ++It)
	{
		AKochEnemyCharacter* Enemy = *It;
		if (Enemy == IgnoredTarget.Get() && GetWorld()->GetTimeSeconds() < IgnoreUntil)
		{
			continue;
		}
		const UKochAwarenessComponent* Awareness = Enemy->IsAlive() ? Enemy->GetAwareness() : nullptr;
		if (!Awareness || Awareness->IsPassive() || Awareness->GetState() == EKochAwareness::Unaware)
		{
			continue; // calm guards are left alone: he is not here to massacre bystanders
		}
		const FVector Chest = BodyPoint(*Enemy, KochAutoplayChestBone, 130.0f);
		const FVector ToChest = Chest - Eye;
		const float Distance = ToChest.Size();
		// On screen, or fighting him from anywhere (turn round to whoever shoots at him).
		const bool bOnScreen = FVector::DotProduct(ToChest / FMath::Max(Distance, 1.0f), View) >= KochAutoplayViewCos;
		const bool bFightingHim = Awareness->GetState() == EKochAwareness::Engage || Awareness->GetState() == EKochAwareness::Hunt;
		if (Distance >= BestDistance || (!bOnScreen && !bFightingHim))
		{
			continue;
		}
		Params.ClearIgnoredSourceObjects();
		Params.AddIgnoredActor(&Player);
		Params.AddIgnoredActor(Enemy);
		if (World->LineTraceTestByChannel(Eye, Chest, ECC_Visibility, Params))
		{
			continue;
		}
		Best = Enemy;
		BestDistance = Distance;
	}
	return Best;
}

bool UKochAutoplaySubsystem::UpdateCombat(AShooterCharacter& Player, float DeltaTime)
{
	const UKochInventoryComponent* Inventory = Player.GetInventory();
	AShooterWeapon* Weapon = Inventory ? Inventory->GetHeldWeapon() : nullptr;
	if (!Weapon)
	{
		return false;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	// push on: after ~18 s of fighting, ignore enemies for a while and walk the route (directors keep sending squads;
	// a run that only fights never reaches the boss). One autoplay at a time, so function statics are enough.
	static double KochPushUntil = 0.0;
	static float KochFightTime = 0.0f;
	if (Now < KochPushUntil)
	{
		ReleaseInputs(Player);
		Target.Reset();
		return false;
	}
	if (Target.IsValid())
	{
		KochFightTime += DeltaTime;
		if (KochFightTime > 18.0f)
		{
			KochFightTime = 0.0f;
			KochPushUntil = Now + 9.0;
			UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: pushing on."));
			ReleaseInputs(Player);
			Target.Reset();
			return false;
		}
	}
	if (Now >= NextTargetScanTime)
	{
		NextTargetScanTime = Now + 0.2;
		if (AKochEnemyCharacter* Found = FindTarget(Player))
		{
			if (Found != Target.Get())
			{
				Target = Found;
				TargetSince = Now;
				AimBone = FMath::FRand() < 0.3f ? KochAutoplayHeadBone : KochAutoplayChestBone;
				NextErrorTime = 0.0;
				NextBurstTime = Now + FMath::FRandRange(0.25, 0.45); // reaction time
				UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: engaging %s."), *Found->GetName());
			}
			LastTargetTime = Now;
		}
	}

	AKochEnemyCharacter* Enemy = Target.Get();
	if (Enemy && Now - TargetSince > KochAutoplayMaxDuel)
	{
		UE_LOG(LogKochSimulator, Display, TEXT("Autoplay: giving up on %s for now."), *Enemy->GetName());
		IgnoredTarget = Enemy;
		IgnoreUntil = Now + KochAutoplayIgnoreTime;
		Target.Reset();
		Enemy = nullptr;
	}
	if (!Enemy || !Enemy->IsAlive() || Now - LastTargetTime > 1.0)
	{
		ReleaseInputs(Player);
		if (Enemy && !Enemy->IsAlive())
		{
			Target.Reset();
		}
		if (BurstsSinceReload >= 4 && !Weapon->IsReloading() && Now - LastTargetTime > 1.5)
		{
			Player.DoReload(); // top up between fights (an empty magazine reloads by itself)
			BurstsSinceReload = 0;
		}
		return Now - LastTargetTime < 1.5; // a short pause after a fight before walking on
	}

	if (Now >= NextErrorTime)
	{
		// Human aim: a wandering error that the bursts sometimes catch.
		NextErrorTime = Now + FMath::FRandRange(0.35, 0.6);
		AimError = FMath::VRand() * FMath::FRandRange(0.0f, AimBone == KochAutoplayHeadBone ? 10.0f : 22.0f);
	}
	const FVector Point = BodyPoint(*Enemy, AimBone, AimBone == KochAutoplayHeadBone ? 165.0f : 130.0f) + AimError;
	const float Error = AimAt(Player, Point, KochAutoplayAimSpeed, DeltaTime);
	if (bFiring)
	{
		if (Now >= BurstUntil)
		{
			Player.DoStopFiring();
			bFiring = false;
			++BurstsSinceReload;
			NextBurstTime = Now + FMath::FRandRange(0.3, 0.55);
		}
	}
	else if (Now >= NextBurstTime && Error < 3.0f && !Weapon->IsReloading())
	{
		Player.DoStartFiring();
		bFiring = true;
		BurstUntil = Now + FMath::FRandRange(0.18, 0.35);
	}
	return true;
}
