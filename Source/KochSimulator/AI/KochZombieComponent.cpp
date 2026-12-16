// See KochZombieComponent.h.

#include "AI/KochZombieComponent.h"
#include "AI/KochAwarenessComponent.h"
#include "AI/KochBoss.h"
#include "AI/KochDifficultySubsystem.h"
#include "AI/KochEnemyCharacter.h"
#include "AI/KochHookEnemy.h"
#include "AI/KochHunter.h"
#include "AI/KochPopulationSubsystem.h"
#include "AI/KochSpecials.h"
#include "Combat/KochDamageTypes.h"
#include "Combat/KochStatusComponent.h"
#include "Combat/KochVoice.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "AIController.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/BlendSpace.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Navigation/PathFollowingComponent.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	TAutoConsoleVariable<int32> CVarKochZombies(
		TEXT("koch.Zombies"), 1,
		TEXT("1: KOCH enemies are green zombies; guards claw instead of shooting (read when they spawn). 0: armed guards."),
		ECVF_Default);

	constexpr float ZombieThink = 0.2f;          // s
	constexpr float ZombieRepath = 0.4f;         // s between path requests
	constexpr float ZombieClawRange = 150.0f;    // cm, centre to centre: starts a claw
	constexpr float ZombieClawReach = 190.0f;    // cm, still hits when the claw lands
	constexpr float ZombieClawDelay = 0.4f;      // s from the start of the clip to the hit
	constexpr float ZombieClawInterval = 1.5f;   // s between two claws
	constexpr float ZombieVoicePitch = 0.6f;     // the guards' pain lines, dragged down to a groan

	/** Scripted at the turnstile (AKochGateEncounter): questions the player and is killed in the opening scene. */
	const FName ZombieGateGuardTag(TEXT("KochGateGuard"));

	// M_KochZombieTint: Scripts/Unreal/ai/setup_zombies.py (modulates the lit skin, so shading and pores stay)
	const TCHAR* const ZombieTintPath = TEXT("/Game/KochSimulator/Combat/M_KochZombieTint.M_KochZombieTint");
	const TCHAR* const ZombieLocomotionPath = TEXT("/Game/Characters/Mannequins/Anims/Unarmed/BS_Idle_Walk_Run.BS_Idle_Walk_Run");
	const TCHAR* const ZombieClawPaths[] = {
		TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_01.MM_Attack_01"),
		TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_02.MM_Attack_02"),
		TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_03.MM_Attack_03"),
	};
	const TCHAR* const ZombieClawSoundPaths[] = {
		TEXT("/Game/KochSimulator/Combat/Audio/A_impactPunch_heavy_001.A_impactPunch_heavy_001"),
		TEXT("/Game/KochSimulator/Combat/Audio/A_impactPunch_heavy_002.A_impactPunch_heavy_002"),
		TEXT("/Game/KochSimulator/Combat/Audio/A_impactPunch_heavy_003.A_impactPunch_heavy_003"),
	};

	float ZombieSpeed(EKochDifficulty Difficulty)
	{
		switch (Difficulty)
		{
		case EKochDifficulty::Easy:   return 210.0f;
		case EKochDifficulty::Medium: return 280.0f;
		default:                      return 350.0f;
		}
	}

	float ZombieClawDamage(EKochDifficulty Difficulty)
	{
		switch (Difficulty)
		{
		case EKochDifficulty::Easy:   return 7.0f;
		case EKochDifficulty::Medium: return 11.0f;
		default:                      return 17.0f;
		}
	}
}

bool UKochZombieComponent::IsEnabled()
{
	return CVarKochZombies.GetValueOnGameThread() != 0;
}

void UKochZombieComponent::Infect(AKochEnemyCharacter& Enemy)
{
	if (!IsEnabled() || Enemy.FindComponentByClass<UKochZombieComponent>())
	{
		return;
	}
	UKochZombieComponent* Infection = NewObject<UKochZombieComponent>(&Enemy, TEXT("Zombie"));
	Infection->Zombie = &Enemy;
	Infection->RegisterComponent();
	Infection->TintSkin();
	Enemy.SetVoicePitch(ZombieVoicePitch * FMath::FRandRange(0.9f, 1.1f));
	Enemy.GetWorldTimerManager().SetTimer(Infection->ThinkTimer, Infection, &UKochZombieComponent::Think, ZombieThink, true,
		FMath::FRandRange(0.5f, 1.0f) * ZombieThink);
}

void UKochZombieComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearAllTimersForObject(this);
	}
	Super::EndPlay(EndPlayReason);
}

void UKochZombieComponent::TintSkin() const
{
	UMaterialInterface* Tint = LoadObject<UMaterialInterface>(nullptr, ZombieTintPath);
	if (!Tint)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Zombies: %s is missing (run Scripts/Unreal/ai/setup_zombies.py)"), ZombieTintPath);
		return;
	}
	// the body (hands, neck) and the face; the outfit keeps its cloth
	Zombie->GetMesh()->SetOverlayMaterial(Tint);
	if (USkeletalMeshComponent* Face = Zombie->GetFaceMesh())
	{
		Face->SetOverlayMaterial(Tint);
	}
}

void UKochZombieComponent::StartShambling()
{
	bStarted = true;
	const AKochEnemyCharacter* Enemy = Zombie.Get();
	bShambler = !Enemy->ActorHasTag(ZombieGateGuardTag) && !Enemy->IsA<AKochBoss>() && !Enemy->IsA<AKochSpecialBase>()
		&& !Enemy->IsA<AKochHunter>() && !Enemy->IsA<AKochHookEnemy>() && !Enemy->IsMarksman();
	if (!bShambler)
	{
		GetWorld()->GetTimerManager().ClearTimer(ThinkTimer); // green only: his own script or fight loop goes on
		return;
	}

	Locomotion = LoadObject<UBlendSpace>(nullptr, ZombieLocomotionPath);
	for (const TCHAR* Path : ZombieClawPaths)
	{
		if (UAnimSequenceBase* Clip = LoadObject<UAnimSequenceBase>(nullptr, Path))
		{
			ClawClips.Add(Clip);
		}
	}
	for (const TCHAR* Path : ZombieClawSoundPaths)
	{
		if (USoundBase* Sound = LoadObject<USoundBase>(nullptr, Path))
		{
			ClawSounds.Add(Sound);
		}
	}
	const float Speed = ZombieSpeed(UKochDifficultySubsystem::GetCurrent(this)) * FMath::FRandRange(0.8f, 1.2f);
	Zombie->SetDisplayName(NSLOCTEXT("KochZombie", "Name", "Zombie"));
	Zombie->SetStaffMode(Locomotion, Speed);
}

void UKochZombieComponent::Think()
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	if (!Enemy || !Enemy->IsAlive())
	{
		GetWorld()->GetTimerManager().ClearAllTimersForObject(this);
		return;
	}
	if (!bStarted)
	{
		StartShambling();
	}
	AAIController* Brain = Cast<AAIController>(Enemy->GetController());
	if (!bShambler || !Brain)
	{
		return;
	}

	// calm: the normal brain patrols; alerted: ours, straight at him
	const EKochAwareness State = Enemy->GetAwareness()->GetState();
	const bool bAlerted = State != EKochAwareness::Unaware;
	if (bAlerted != bBrainStopped)
	{
		if (UStateTreeAIComponent* Tree = Brain->FindComponentByClass<UStateTreeAIComponent>())
		{
			if (bAlerted)
			{
				Tree->StopLogic(TEXT("Zombie"));
			}
			else
			{
				Tree->RestartLogic();
			}
		}
		bBrainStopped = bAlerted;
	}
	const UKochStatusComponent* Status = Enemy->GetStatusComponent();
	if (!bAlerted || Enemy->IsBlinded() || (Status && !Status->CanAttack()) || UKochCinematicSubsystem::IsCinematicPlaying(this))
	{
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	if (Now >= NextGroanTime)
	{
		NextGroanTime = Now + FMath::FRandRange(4.0, 9.0);
		Enemy->Speak(FMath::RandBool() ? EKochVoiceCue::DyingBreath : EKochVoiceCue::Choke);
	}

	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!Player || Player->ActorHasTag(FName("Dead")))
	{
		return;
	}
	const bool bKnowsHim = State == EKochAwareness::Engage || State == EKochAwareness::Hunt;
	if (bKnowsHim && FVector::DistSquared(Enemy->GetActorLocation(), Player->GetActorLocation()) < FMath::Square(ZombieClawRange))
	{
		if (Now >= NextClawTime)
		{
			NextClawTime = Now + ZombieClawInterval * FMath::FRandRange(0.85, 1.2);
			Claw(*Player);
		}
		return;
	}
	if (Now >= NextRepathTime && !GetWorld()->GetTimerManager().IsTimerActive(WalkTimer))
	{
		NextRepathTime = Now + ZombieRepath;
		const FVector Goal = bKnowsHim ? Player->GetActorLocation() : Enemy->GetAwareness()->GetLastKnownLocation();
		if (Brain->MoveToLocation(Goal, 60.0f, false, true, true, true) == EPathFollowingRequestResult::Failed)
		{
			Brain->MoveToLocation(Goal, 60.0f, false, false, false, true);
		}
	}
}

void UKochZombieComponent::Claw(APawn& Player)
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	if (AAIController* Brain = Cast<AAIController>(Enemy->GetController()))
	{
		Brain->StopMovement();
	}
	Enemy->SetActorRotation(FRotator(0.0, (Player.GetActorLocation() - Enemy->GetActorLocation()).Rotation().Yaw, 0.0));
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (!ClawClips.IsEmpty())
	{
		UAnimSequenceBase* Clip = ClawClips[FMath::RandHelper(ClawClips.Num())];
		Enemy->GetMesh()->PlayAnimation(Clip, /*bLooping*/ false);
		Timers.SetTimer(WalkTimer, this, &UKochZombieComponent::ResumeWalk, FMath::Clamp(Clip->GetPlayLength(), 0.5f, 1.2f), false);
	}
	Timers.SetTimer(ClawTimer, this, &UKochZombieComponent::LandClaw, ZombieClawDelay, false);
}

void UKochZombieComponent::LandClaw()
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!Enemy || !Enemy->IsAlive() || !Player || UKochPopulationSubsystem::IsPlayerShielded(this))
	{
		return;
	}
	const FVector ToPlayer = Player->GetActorLocation() - Enemy->GetActorLocation();
	const UKochStatusComponent* Status = Enemy->GetStatusComponent();
	if (ToPlayer.SizeSquared() > FMath::Square(ZombieClawReach) || (Status && !Status->CanAttack()))
	{
		return; // he stepped back in time, or shot the claw away
	}
	const FVector Push = ToPlayer.GetSafeNormal2D();
	const FHitResult Hit(Player, nullptr, Player->GetActorLocation(), -Push);
	UGameplayStatics::ApplyPointDamage(Player, ZombieClawDamage(UKochDifficultySubsystem::GetCurrent(this)), Push, Hit,
		Enemy->GetController(), Enemy, UKochMeleeDamageType::StaticClass());
	if (!ClawSounds.IsEmpty())
	{
		UGameplayStatics::PlaySoundAtLocation(this, ClawSounds[FMath::RandHelper(ClawSounds.Num())], Player->GetActorLocation());
	}
}

void UKochZombieComponent::ResumeWalk()
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	if (Enemy && Enemy->IsAlive() && Locomotion)
	{
		Enemy->GetMesh()->PlayAnimation(Locomotion, /*bLooping*/ true);
	}
}
