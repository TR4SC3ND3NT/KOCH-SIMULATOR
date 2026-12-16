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
#include "AI/KochZombieAnimInstance.h"
#include "Combat/KochDamageTypes.h"
#include "Combat/KochGasCloud.h"
#include "Combat/KochStatusComponent.h"
#include "Combat/KochVoice.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "Player/KochHurtFeedbackComponent.h"
#include "Weapons/KochThrowable.h"
#include "AIController.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Navigation/PathFollowingComponent.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	TAutoConsoleVariable<int32> CVarKochZombies(
		TEXT("koch.Zombies"), 1,
		TEXT("1: KOCH enemies are green zombies of twelve kinds (read when they spawn). 0: armed guards."),
		ECVF_Default);

	TAutoConsoleVariable<int32> CVarKochZombieKind(
		TEXT("koch.ZombieKind"), -1,
		TEXT("Testing: every new zombie is of this kind (0 walker, 1 runner, 2 leaper, 3 screamer, 4 bruiser, 5 crawler, 6 gunner, 7 bomber, 8 toxic, 9 stalker, 10 berserker, 11 armoured). -1 = mixed."),
		ECVF_Default);

	constexpr float ZombieThink = 0.1f;          // s
	constexpr double ZombieRepath = 0.35;        // s between path requests
	constexpr float ZombieClawRange = 155.0f;    // cm, centre to centre: starts a claw
	constexpr float ZombieClawReach = 200.0f;    // cm, still hits when the claw lands
	constexpr double ZombieClawInterval = 1.15;  // s between two claws
	constexpr float ZombieVoicePitch = 0.6f;     // the guards' pain lines, dragged down to a groan
	constexpr float ZombieBaldShare = 0.65f;
	constexpr double ZombieScareCooldown = 16.0; // s in the world between two frights: rare enough to work
	constexpr float ZombiePounceMin = 330.0f;    // cm
	constexpr float ZombiePounceMax = 850.0f;
	constexpr float ZombieScreamRange = 2000.0f;
	constexpr float ZombieCallRange = 4000.0f;   // who hears the scream
	constexpr float ZombieFuseRange = 260.0f;
	constexpr float ZombieRushRange = 620.0f;    // the stalker drops the game and comes
	constexpr double ZombieWatchLimit = 5.0;     // s he stands under the player's eyes

	/** Scripted at the turnstile (AKochGateEncounter): questions the player and is killed in the opening scene. */
	const FName ZombieGateGuardTag(TEXT("KochGateGuard"));

	// M_KochZombieTint: Scripts/Unreal/ai/setup_zombies.py (modulates the lit skin, so shading and pores stay)
	const TCHAR* const ZombieGrimePath = TEXT("/Game/KochSimulator/Combat/M_KochZombieGrime.M_KochZombieGrime");
	const TCHAR* const ZombieTintPath = TEXT("/Game/KochSimulator/Combat/M_KochZombieTint.M_KochZombieTint");
	const FString ZombieClips = TEXT("/Game/Characters/Mannequins/Anims/Unarmed/");
	const FString ZombieCrouchClips = TEXT("/Game/Characters/Heroes/Mannequin/Animations/Locomotion/Rifle/");
	const FString ZombieSounds = TEXT("/Game/KochSimulator/Audio/Zombies/");   // make_zombie_sounds.py

	struct FZombieKind
	{
		const TCHAR* Name;
		float Weight;       // how often, against the others
		float Speed;        // x base speed
		float Health;       // x tuned health
		float Damage;       // x claw damage
		float Size;         // x body size
		FLinearColor Skin;  // multiplier on the lit skin
		FKochZombiePosture Posture;
	};

	// Hunch, HeadHang, HeadTilt, Reach, ReachSplit, Sway, Limp
	const FZombieKind KochZombieKinds[] = {
		{ TEXT("Walker"),    16.0f, 1.00f, 1.0f, 1.0f, 1.00f, FLinearColor(0.20f, 0.85f, 0.16f), { 22.0f, 10.0f, 12.0f, 68.0f, 18.0f, 6.0f, 0.16f } },
		{ TEXT("Runner"),    14.0f, 1.95f, 0.7f, 0.8f, 0.98f, FLinearColor(0.20f, 0.95f, 0.10f), { 26.0f, -14.0f, 6.0f, 40.0f, 10.0f, 4.0f, 0.04f } },
		{ TEXT("Leaper"),    12.0f, 1.45f, 0.8f, 1.2f, 0.95f, FLinearColor(0.15f, 0.75f, 0.35f), { 40.0f, -30.0f, 8.0f, 30.0f, 24.0f, 5.0f, 0.06f } },
		{ TEXT("Screamer"),   7.0f, 1.10f, 0.8f, 0.7f, 1.00f, FLinearColor(0.34f, 1.00f, 0.80f), { 12.0f, 18.0f, 22.0f, 15.0f, 30.0f, 8.0f, 0.12f } },
		{ TEXT("Bruiser"),    8.0f, 0.95f, 2.6f, 1.9f, 1.18f, FLinearColor(0.12f, 0.50f, 0.10f), { 18.0f, 4.0f, 4.0f, 18.0f, 6.0f, 9.0f, 0.05f } },
		{ TEXT("Crawler"),    8.0f, 0.95f, 0.7f, 1.0f, 0.95f, FLinearColor(0.20f, 0.70f, 0.14f), { 30.0f, -34.0f, 16.0f, 25.0f, 25.0f, 10.0f, 0.22f } },
		{ TEXT("Gunner"),     9.0f, 1.00f, 1.0f, 1.0f, 1.00f, FLinearColor(0.25f, 0.80f, 0.20f), {} },
		{ TEXT("Bomber"),     8.0f, 1.75f, 0.6f, 1.0f, 1.04f, FLinearColor(0.36f, 1.00f, 0.04f), { 16.0f, -6.0f, 10.0f, 75.0f, 8.0f, 11.0f, 0.10f } },
		{ TEXT("Toxic"),      7.0f, 0.90f, 1.3f, 1.0f, 1.06f, FLinearColor(0.24f, 1.00f, 0.05f), { 30.0f, 14.0f, 18.0f, 55.0f, 12.0f, 9.0f, 0.20f } },
		{ TEXT("Stalker"),   10.0f, 2.05f, 0.9f, 1.4f, 1.02f, FLinearColor(0.15f, 0.60f, 0.28f), { 8.0f, 20.0f, 28.0f, 6.0f, 4.0f, 1.0f, 0.00f } },
		{ TEXT("Berserker"),  7.0f, 1.15f, 1.5f, 1.2f, 1.05f, FLinearColor(0.17f, 0.62f, 0.08f), { 20.0f, -8.0f, 8.0f, 50.0f, 20.0f, 7.0f, 0.02f } },
		{ TEXT("Armoured"),   7.0f, 0.90f, 2.4f, 1.2f, 1.02f, FLinearColor(0.18f, 0.65f, 0.22f), { 14.0f, 6.0f, 6.0f, 48.0f, 12.0f, 5.0f, 0.10f } },
	};
	static_assert(UE_ARRAY_COUNT(KochZombieKinds) == static_cast<int32>(EKochZombieKind::Count), "one row per kind");

	float ZombieSpeed(EKochDifficulty Difficulty)
	{
		switch (Difficulty)
		{
		case EKochDifficulty::Easy:   return 220.0f;
		case EKochDifficulty::Medium: return 290.0f;
		default:                      return 340.0f;
		}
	}

	// the player has 500 health
	float ZombieClawDamage(EKochDifficulty Difficulty)
	{
		switch (Difficulty)
		{
		case EKochDifficulty::Easy:   return 14.0f;
		case EKochDifficulty::Medium: return 27.0f;
		default:                      return 42.0f;
		}
	}

	UAnimSequenceBase* ZombieClip(const FString& Folder, const TCHAR* Name)
	{
		const FString Leaf = FPaths::GetBaseFilename(Name);
		return LoadObject<UAnimSequenceBase>(nullptr, *(Folder + Name + TEXT(".") + Leaf));
	}

	USoundBase* ZombieSound(const TCHAR* Name)
	{
		return LoadObject<USoundBase>(nullptr, *(ZombieSounds + Name + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	EKochZombieKind RollKind()
	{
		if (const int32 Forced = CVarKochZombieKind.GetValueOnGameThread(); Forced >= 0 && Forced < static_cast<int32>(EKochZombieKind::Count))
		{
			return static_cast<EKochZombieKind>(Forced);
		}
		float Total = 0.0f;
		for (const FZombieKind& Row : KochZombieKinds)
		{
			Total += Row.Weight;
		}
		float Roll = FMath::FRand() * Total;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(KochZombieKinds); ++Index)
		{
			Roll -= KochZombieKinds[Index].Weight;
			if (Roll <= 0.0f)
			{
				return static_cast<EKochZombieKind>(Index);
			}
		}
		return EKochZombieKind::Walker;
	}

	APawn* ZombiePrey(const UObject* Context)
	{
		const APlayerController* PC = Context->GetWorld()->GetFirstPlayerController();
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		return Pawn && !Pawn->ActorHasTag(FName("Dead")) ? Pawn : nullptr;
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
	Infection->TintSkin(KochZombieKinds[0].Skin);
	Infection->SoilClothes();
	Enemy.SetVoicePitch(ZombieVoicePitch * FMath::FRandRange(0.85f, 1.1f));
	Enemy.GetWorldTimerManager().SetTimer(Infection->ThinkTimer, Infection, &UKochZombieComponent::Think, ZombieThink, true,
		FMath::FRandRange(0.5f, 1.0f) * ZombieThink);
}

void UKochZombieComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearAllTimersForObject(this);
	}
	if (AKochEnemyCharacter* Enemy = Zombie.Get())
	{
		Enemy->OnEnemyDamaged.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

void UKochZombieComponent::TintSkin(const FLinearColor& Colour)
{
	UMaterialInterface* Tint = LoadObject<UMaterialInterface>(nullptr, ZombieTintPath);
	if (!Tint)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Zombies: %s is missing (run Scripts/Unreal/ai/setup_zombies.py)"), ZombieTintPath);
		return;
	}
	UMaterialInstanceDynamic* Skin = UMaterialInstanceDynamic::Create(Tint, this);
	Skin->SetVectorParameterValue(TEXT("Tint"), Colour);
	// the body (hands, neck) and the face; the outfit keeps its cloth
	Zombie->GetMesh()->SetOverlayMaterial(Skin);
	if (USkeletalMeshComponent* Face = Zombie->GetFaceMesh())
	{
		Face->SetOverlayMaterial(Skin);
	}
}

void UKochZombieComponent::ThinHair(float BaldShare)
{
	// Seven haired zombies cost about 17 fps on an M5 (33 against 50): most are bald, none keeps brows, beard or hair shadows.
	// Grooms by class name, as in KochGore.cpp: no module dependency on the hair plugin. Hidden at spawn, never put back.
	const bool bBald = FMath::FRand() < BaldShare;
	TInlineComponentArray<UPrimitiveComponent*> Parts(Zombie.Get());
	for (UPrimitiveComponent* Part : Parts)
	{
		if (Part->GetClass()->GetName().Contains(TEXT("Groom")))
		{
			Part->SetCastShadow(false);
			if (bBald || Part->GetFName() != TEXT("Hair"))
			{
				Part->SetVisibility(false);
			}
		}
	}
}

void UKochZombieComponent::SoilClothes()
{
	UMaterialInterface* Grime = LoadObject<UMaterialInterface>(nullptr, ZombieGrimePath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Grime)
	{
		return;
	}
	UMaterialInstanceDynamic* Dirt = UMaterialInstanceDynamic::Create(Grime, this);
	Dirt->SetScalarParameterValue(TEXT("Shift"), FMath::FRand()); // no two stained alike
	CoverClothes(Dirt);
}

void UKochZombieComponent::CoverClothes(UMaterialInterface* Overlay) const
{
	TInlineComponentArray<USkeletalMeshComponent*> Parts(Zombie.Get());
	for (USkeletalMeshComponent* Part : Parts)
	{
		if (Part != Zombie->GetMesh() && Part != Zombie->GetFaceMesh() && Part->GetAttachParent() == Zombie->GetMesh())
		{
			Part->SetOverlayMaterial(Overlay);
		}
	}
}

void UKochZombieComponent::DressAsBoss()
{
	TintSkin(FLinearColor(0.62f, 0.95f, 0.55f));
	if (UMaterialInterface* Tint = LoadObject<UMaterialInterface>(nullptr, ZombieTintPath))
	{
		UMaterialInstanceDynamic* Blood = UMaterialInstanceDynamic::Create(Tint, this);
		Blood->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.75f, 0.03f, 0.025f));
		CoverClothes(Blood);
	}
}

void UKochZombieComponent::PlayVoice(const TCHAR* Name, float Volume, float Pitch) const
{
	if (USoundBase* Sound = ZombieSound(Name))
	{
		USoundAttenuation* Range = LoadObject<USoundAttenuation>(nullptr, TEXT("/Game/KochSimulator/Combat/Audio/ATT_Voice.ATT_Voice"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Zombie->GetPawnViewLocation(), Volume, Pitch * FMath::FRandRange(0.94f, 1.06f), 0.0f, Range);
	}
}

bool UKochZombieComponent::Scare(const UObject* WorldContextObject, const FVector& From, float MaxDistance)
{
	UWorld* World = WorldContextObject->GetWorld();
	APawn* Player = ZombiePrey(WorldContextObject);
	static TWeakObjectPtr<UWorld> LastWorld;
	static double LastScare = -1.0e9;
	const double Now = World->GetTimeSeconds();
	if (LastWorld != World)
	{
		LastWorld = World;
		LastScare = -1.0e9;
	}
	if (!Player || Now - LastScare < ZombieScareCooldown || FVector::Dist(From, Player->GetActorLocation()) > MaxDistance
		|| UKochPopulationSubsystem::IsPlayerShielded(WorldContextObject))
	{
		return false;
	}
	LastScare = Now;
	if (USoundBase* Stinger = ZombieSound(TEXT("A_Z_Stinger")))
	{
		UGameplayStatics::PlaySound2D(WorldContextObject, Stinger, 1.0f);
	}
	if (UKochHurtFeedbackComponent* Feedback = UKochHurtFeedbackComponent::FindOrAdd(Cast<ACharacter>(Player)))
	{
		Feedback->AddViewPunch(FRotator(5.0f, FMath::RandBool() ? 4.0f : -4.0f, 0.0f)); // he starts
	}
	return true;
}

UKochZombieAnimInstance* UKochZombieComponent::SetUpBody(USkeletalMeshComponent& Body)
{
	UAnimSequenceBase* Idle = ZombieClip(ZombieClips, TEXT("MM_Idle"));
	UAnimSequenceBase* Walk = ZombieClip(ZombieClips, TEXT("Walk/MF_Unarmed_Walk_Fwd"));
	UAnimSequenceBase* Jog = ZombieClip(ZombieClips, TEXT("Jog/MF_Unarmed_Jog_Fwd"));
	if (!Idle || !Walk || !Jog)
	{
		return nullptr;
	}
	Body.SetAnimInstanceClass(UKochZombieAnimInstance::StaticClass());
	UKochZombieAnimInstance* Instance = Cast<UKochZombieAnimInstance>(Body.GetAnimInstance());
	if (Instance)
	{
		Instance->SetGait(Idle, Walk, Jog, 295.0f, 553.0f); // measured on the planted foot
	}
	return Instance;
}

void UKochZombieComponent::SetSpeed(float Scale)
{
	const double Now = GetWorld()->GetTimeSeconds();
	const float Speed = BaseSpeed * Scale * (Now < FrenzyUntil ? 1.35f : 1.0f);
	UCharacterMovementComponent* Move = Zombie->GetCharacterMovement();
	Move->MaxWalkSpeed = Speed;
	Move->MaxWalkSpeedCrouched = Speed;
}

void UKochZombieComponent::Turn()
{
	bTurned = true;
	AKochEnemyCharacter* Enemy = Zombie.Get();
	bShambler = !Enemy->ActorHasTag(ZombieGateGuardTag) && !Enemy->IsA<AKochBoss>() && !Enemy->IsA<AKochSpecialBase>()
		&& !Enemy->IsA<AKochHunter>() && !Enemy->IsA<AKochHookEnemy>() && !Enemy->IsMarksman();
	if (!bShambler)
	{
		GetWorld()->GetTimerManager().ClearTimer(ThinkTimer); // green only: his own script or fight loop goes on
		return;
	}

	Kind = RollKind();
	const FZombieKind& Row = KochZombieKinds[static_cast<int32>(Kind)];
	const EKochDifficulty Difficulty = UKochDifficultySubsystem::GetCurrent(this);
	BaseSpeed = ZombieSpeed(Difficulty) * FMath::FRandRange(0.88f, 1.12f);
	ClawDamage = ZombieClawDamage(Difficulty) * Row.Damage;
	TintSkin(Row.Skin);
	ThinHair(ZombieBaldShare);
	Enemy->SetDisplayName(FText::FromString(FString::Printf(TEXT("Zombie %s"), Row.Name)));
	Enemy->ScaleHealth(Row.Health);
	Enemy->OnPawnDeath.AddUniqueDynamic(this, &UKochZombieComponent::HandleDeath);
	if (Kind == EKochZombieKind::Gunner)
	{
		// kept his gun and half his training: the normal shooter brain runs him
		GetWorld()->GetTimerManager().ClearTimer(ThinkTimer);
		return;
	}

	Enemy->SetStaffMode(nullptr, BaseSpeed * Row.Speed); // takes the gun
	if (!FMath::IsNearlyEqual(Row.Size, 1.0f))
	{
		const float HalfBefore = Enemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		Enemy->SetActorScale3D(Enemy->GetActorScale3D() * Row.Size);
		Enemy->AddActorWorldOffset(FVector(0.0, 0.0, Enemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - HalfBefore + 2.0));
	}
	Anim = SetUpBody(*Enemy->GetMesh());
	if (Anim)
	{
		FKochZombiePosture Posture = Row.Posture;
		// no two alike
		Posture.Hunch *= FMath::FRandRange(0.75f, 1.2f);
		Posture.HeadTilt *= FMath::RandBool() ? FMath::FRandRange(0.6f, 1.2f) : -FMath::FRandRange(0.6f, 1.2f);
		Posture.ReachSplit *= FMath::RandBool() ? 1.0f : -1.0f;
		Posture.Limp *= FMath::FRandRange(0.5f, 1.2f);
		Anim->Posture = Posture;
		if (Kind == EKochZombieKind::Crawler)
		{
			UAnimSequenceBase* Low = ZombieClip(ZombieCrouchClips, TEXT("MM_Rifle_Crouch_Idle"));
			UAnimSequenceBase* Creep = ZombieClip(ZombieCrouchClips, TEXT("MM_Rifle_Crouch_Walk_Fwd"));
			if (Low && Creep)
			{
				Anim->SetGait(Low, Creep, Creep, 276.0f, 277.0f);
				Enemy->Crouch();
			}
		}
	}
	Enemy->OnEnemyDamaged.AddUObject(this, &UKochZombieComponent::HandleDamaged);
	// he turns into his walk instead of gliding sideways
	UCharacterMovementComponent* Move = Enemy->GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	Move->bUseControllerDesiredRotation = false;
	Move->RotationRate = FRotator(0.0, Kind == EKochZombieKind::Bruiser ? 200.0 : 380.0, 0.0);
	Enemy->bUseControllerRotationYaw = false;
	NextTrickTime = GetWorld()->GetTimeSeconds() + FMath::FRandRange(0.5, 2.0);
}

void UKochZombieComponent::Frenzy(float Seconds)
{
	FrenzyUntil = FMath::Max(FrenzyUntil, GetWorld()->GetTimeSeconds() + Seconds);
}

bool UKochZombieComponent::PlayerLooksAtMe(const APawn& Player) const
{
	const FVector To = Zombie->GetActorLocation() - Player.GetPawnViewLocation();
	return FVector::DotProduct(Player.GetBaseAimRotation().Vector(), To.GetSafeNormal()) > 0.72;
}

void UKochZombieComponent::Think()
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	if (!Enemy || !Enemy->IsAlive())
	{
		if (Kind != EKochZombieKind::Bomber || bExploded)
		{
			GetWorld()->GetTimerManager().ClearAllTimersForObject(this);
		}
		return;
	}
	if (!bTurned)
	{
		Turn();
	}
	AAIController* Brain = Cast<AAIController>(Enemy->GetController());
	if (!bShambler || Kind == EKochZombieKind::Gunner || !Brain)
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
	if (Anim)
	{
		Anim->SetReaching(bAlerted);
	}
	const UKochStatusComponent* Status = Enemy->GetStatusComponent();
	if (!bAlerted || bPouncing || Enemy->IsBlinded() || (Status && !Status->CanAttack()) || UKochCinematicSubsystem::IsCinematicPlaying(this))
	{
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	APawn* Player = ZombiePrey(this);
	if (!Player)
	{
		return;
	}
	const float Distance = static_cast<float>(FVector::Dist(Enemy->GetActorLocation(), Player->GetActorLocation()));
	if (Now >= NextGroanTime)
	{
		NextGroanTime = Now + FMath::FRandRange(3.0, 7.0);
		static const TCHAR* const Growls[] = { TEXT("A_Z_Growl_01"), TEXT("A_Z_Growl_02"), TEXT("A_Z_Growl_03"), TEXT("A_Z_Growl_04") };
		if (Kind != EKochZombieKind::Stalker) // nobody hears him coming
		{
			PlayVoice(Growls[FMath::RandHelper(UE_ARRAY_COUNT(Growls))], 0.8f, 1.0f / FMath::Max(0.8f, KochZombieKinds[static_cast<int32>(Kind)].Size));
		}
	}
	if (Now < BusyUntil)
	{
		return;
	}
	if (Anim)
	{
		Anim->SetStaring(Distance < 650.0f);
	}
	const bool bKnowsHim = State == EKochAwareness::Engage || State == EKochAwareness::Hunt;
	const bool bSees = Enemy->GetAwareness()->HasLineOfSight();
	if (bKnowsHim && DoTrick(*Player, Distance, bSees, Now))
	{
		return;
	}
	if (bKnowsHim && Distance < ZombieClawRange * Enemy->GetActorScale3D().Z)
	{
		if (Now >= NextClawTime)
		{
			Claw(*Player);
		}
		return;
	}
	if (Now >= NextRepathTime)
	{
		NextRepathTime = Now + ZombieRepath;
		const FVector Goal = bKnowsHim ? Player->GetActorLocation() : Enemy->GetAwareness()->GetLastKnownLocation();
		if (Brain->MoveToLocation(Goal, 60.0f, false, true, true, false) == EPathFollowingRequestResult::Failed)
		{
			Brain->MoveToLocation(Goal, 60.0f, false, false, false, false);
		}
	}
}

bool UKochZombieComponent::DoTrick(APawn& Player, float Distance, bool bSees, double Now)
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	AAIController* Brain = Cast<AAIController>(Enemy->GetController());
	const float Speed = KochZombieKinds[static_cast<int32>(Kind)].Speed;
	switch (Kind)
	{
	case EKochZombieKind::Leaper:
		SetSpeed(Speed);
		if (bSees && Now >= NextTrickTime && Distance > ZombiePounceMin && Distance < ZombiePounceMax && FMath::Abs(Player.GetActorLocation().Z - Enemy->GetActorLocation().Z) < 160.0)
		{
			Pounce(Player);
			return true;
		}
		return false;

	case EKochZombieKind::Screamer:
		SetSpeed(Speed);
		if (bSees && Now >= NextTrickTime && Distance < ZombieScreamRange)
		{
			Scream(Player);
			return true;
		}
		return false;

	case EKochZombieKind::Bomber:
		SetSpeed(Speed);
		if (Distance < ZombieFuseRange)
		{
			// the fuse: he stops, swells with a scream, and the player has a moment to run
			BusyUntil = Now + 5.0;
			Brain->StopMovement();
			PlayVoice(TEXT("A_Z_Fuse"), 1.0f, 1.0f);
			if (Anim)
			{
				Anim->StartScream(1.2f);
			}
			GetWorld()->GetTimerManager().SetTimer(TrickTimer, this, &UKochZombieComponent::Explode, 0.85f, false);
			return true;
		}
		return false;

	case EKochZombieKind::Stalker:
		if (bRushing)
		{
			SetSpeed(Speed);
			return false;
		}
		if (Distance < ZombieRushRange)
		{
			bRushing = true;
			PlayVoice(TEXT("A_Z_Scream_02"), 1.0f, 1.15f);
			Scare(this, Enemy->GetActorLocation(), 900.0f);
			return false;
		}
		if (bSees && PlayerLooksAtMe(Player))
		{
			// seen: he stands there and looks back
			if (WatchedSince < 0.0)
			{
				WatchedSince = Now;
			}
			if (Now - WatchedSince < ZombieWatchLimit)
			{
				Brain->StopMovement();
				return true;
			}
			bRushing = true;
			PlayVoice(TEXT("A_Z_Scream_02"), 1.0f, 1.0f);
			return false;
		}
		WatchedSince = -1.0;
		SetSpeed(Speed * 0.75f);
		return false;

	case EKochZombieKind::Berserker:
	{
		const float Left = Enemy->GetHealthShare();
		SetSpeed(Speed * FMath::Lerp(1.9f, 1.0f, Left));
		return false;
	}

	default:
		SetSpeed(Speed);
		return false;
	}
}

void UKochZombieComponent::Pounce(const APawn& Player)
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	const double Now = GetWorld()->GetTimeSeconds();
	NextTrickTime = Now + FMath::FRandRange(4.0, 6.5);
	BusyUntil = Now + 2.2;
	if (AAIController* Brain = Cast<AAIController>(Enemy->GetController()))
	{
		Brain->StopMovement();
	}
	Enemy->SetActorRotation(FRotator(0.0, (Player.GetActorLocation() - Enemy->GetActorLocation()).Rotation().Yaw, 0.0));
	PlayVoice(TEXT("A_Z_Leap"), 1.0f, 1.0f);
	if (Anim)
	{
		Anim->PlayClip(ZombieClip(ZombieClips, TEXT("Jump/MM_Jump")), 1.1f, 0.15f, 0.2f);
	}
	// he gathers himself first: the cue to step aside or shoot
	GetWorld()->GetTimerManager().SetTimer(TrickTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		AKochEnemyCharacter* Jumper = Zombie.Get();
		APawn* Prey = ZombiePrey(this);
		if (!Jumper || !Jumper->IsAlive() || !Prey)
		{
			return;
		}
		const FVector Lead = Prey->GetActorLocation() + Prey->GetVelocity() * 0.25 - Jumper->GetActorLocation();
		const double Flight = 0.62;
		const double Gravity = -GetWorld()->GetGravityZ() * Jumper->GetCharacterMovement()->GravityScale;
		FVector Throw = Lead.GetSafeNormal2D() * FMath::Min(Lead.Size2D() / Flight, 1500.0);
		Throw.Z = FMath::Clamp(Lead.Z / Flight + 0.5 * Gravity * Flight, 150.0, 620.0);
		Jumper->LaunchCharacter(Throw, true, true);
		bPouncing = true;
		if (Anim)
		{
			Anim->PlayClip(ZombieClip(ZombieClips, TEXT("Jump/MM_Fall_Loop")), 1.0f, 0.12f, 0.15f, 1.4f);
		}
		Scare(this, Jumper->GetActorLocation(), 700.0f);
		GetWorld()->GetTimerManager().SetTimer(TrickTimer, this, &UKochZombieComponent::EndPounce, 0.05f, true, 0.15f);
	}), 0.38f, false);
}

void UKochZombieComponent::EndPounce()
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	if (!Enemy || !Enemy->IsAlive())
	{
		GetWorld()->GetTimerManager().ClearTimer(TrickTimer);
		return;
	}
	APawn* Player = ZombiePrey(this);
	const bool bOnHim = Player && FVector::Dist(Enemy->GetActorLocation(), Player->GetActorLocation()) < 170.0;
	if (!bOnHim && Enemy->GetCharacterMovement()->IsFalling())
	{
		return;
	}
	GetWorld()->GetTimerManager().ClearTimer(TrickTimer);
	bPouncing = false;
	BusyUntil = GetWorld()->GetTimeSeconds() + 0.45;
	if (Anim)
	{
		Anim->PlayClip(ZombieClip(ZombieClips, TEXT("Jump/MM_Land")), 1.3f, 0.08f, 0.25f, 0.5f);
	}
	if (bOnHim)
	{
		Enemy->GetCharacterMovement()->StopMovementImmediately();
		Hurt(*Player, ClawDamage * 1.4f, 420.0f);
	}
}

void UKochZombieComponent::Scream(const APawn& Player)
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	const double Now = GetWorld()->GetTimeSeconds();
	NextTrickTime = Now + FMath::FRandRange(12.0, 18.0);
	BusyUntil = Now + 1.9;
	if (AAIController* Brain = Cast<AAIController>(Enemy->GetController()))
	{
		Brain->StopMovement();
	}
	Enemy->SetActorRotation(FRotator(0.0, (Player.GetActorLocation() - Enemy->GetActorLocation()).Rotation().Yaw, 0.0));
	if (Anim)
	{
		Anim->StartScream(1.7f);
	}
	static const TCHAR* const Screams[] = { TEXT("A_Z_Scream_01"), TEXT("A_Z_Scream_02"), TEXT("A_Z_Scream_03") };
	PlayVoice(Screams[FMath::RandHelper(UE_ARRAY_COUNT(Screams))], 1.0f, 1.0f);
	Scare(this, Enemy->GetActorLocation(), 1200.0f);
	// the others come, and they come faster
	for (TActorIterator<AKochEnemyCharacter> It(GetWorld()); It; ++It)
	{
		if (*It == Enemy || !It->IsAlive() || FVector::Dist(It->GetActorLocation(), Enemy->GetActorLocation()) > ZombieCallRange)
		{
			continue;
		}
		It->GetAwareness()->ReceiveCallout(const_cast<APawn*>(&Player), Player.GetActorLocation(), Player.GetVelocity(), Now);
		if (UKochZombieComponent* Other = It->FindComponentByClass<UKochZombieComponent>())
		{
			Other->Frenzy(9.0f);
		}
	}
}

void UKochZombieComponent::Explode()
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	if (!Enemy || bExploded)
	{
		return;
	}
	bExploded = true;
	UClass* Frag = LoadClass<AKochThrowable>(nullptr, TEXT("/Game/KochSimulator/Weapons/Throwables/BP_KochFrag.BP_KochFrag_C"));
	const FTransform At(Enemy->GetActorLocation());
	if (AKochThrowable* Blast = Frag ? GetWorld()->SpawnActorDeferred<AKochThrowable>(Frag, At, Enemy, Enemy, ESpawnActorCollisionHandlingMethod::AlwaysSpawn) : nullptr)
	{
		Blast->SetFuse(0.02f);
		Blast->FinishSpawning(At);
	}
	if (Enemy->IsAlive())
	{
		UGameplayStatics::ApplyDamage(Enemy, 100000.0f, nullptr, Enemy, nullptr);
	}
}

void UKochZombieComponent::HandleDeath()
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	if (!Enemy)
	{
		return;
	}
	if (Kind == EKochZombieKind::Bomber && !bExploded)
	{
		GetWorld()->GetTimerManager().SetTimer(TrickTimer, this, &UKochZombieComponent::Explode, 0.18f, false); // shot down: he still goes off
	}
	else if (Kind == EKochZombieKind::Toxic)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		GetWorld()->SpawnActor<AKochGasCloud>(AKochGasCloud::StaticClass(), Enemy->GetActorLocation() - FVector(0.0, 0.0, 60.0), FRotator::ZeroRotator, Params);
	}
}

void UKochZombieComponent::HandleDamaged(AKochEnemyCharacter* Enemy, float Damage, AController* InstigatorController, AActor* Causer)
{
	const APawn* Shooter = InstigatorController ? InstigatorController->GetPawn() : nullptr;
	if (Anim && Shooter && Enemy->IsAlive())
	{
		const float Weight = Kind == EKochZombieKind::Bruiser || Kind == EKochZombieKind::Armoured ? 0.4f : 1.0f;
		Anim->AddFlinch(Enemy->GetActorLocation() - Shooter->GetActorLocation(), FMath::Clamp(Damage * 0.35f, 5.0f, 20.0f) * Weight);
	}
}

void UKochZombieComponent::Claw(APawn& Player)
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	const double Now = GetWorld()->GetTimeSeconds();
	if (AAIController* Brain = Cast<AAIController>(Enemy->GetController()))
	{
		Brain->StopMovement();
	}
	Enemy->SetActorRotation(FRotator(0.0, (Player.GetActorLocation() - Enemy->GetActorLocation()).Rotation().Yaw, 0.0));
	const float Rate = Kind == EKochZombieKind::Bruiser ? 0.8f : Kind == EKochZombieKind::Berserker ? 1.45f : 1.15f;
	if (Anim)
	{
		const int32 Arms = FMath::RandHelper(3); // left, right, both
		Anim->StartClaw(Arms != 1, Arms != 0, 0.95f / Rate, 0.38f);
	}
	BusyUntil = Now + 0.75 / Rate;
	NextClawTime = Now + ZombieClawInterval / Rate * FMath::FRandRange(0.9, 1.25);
	GetWorld()->GetTimerManager().SetTimer(ClawTimer, this, &UKochZombieComponent::LandClaw, 0.36f / Rate, false);
}

void UKochZombieComponent::LandClaw()
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	APawn* Player = ZombiePrey(this);
	if (!Enemy || !Enemy->IsAlive() || !Player)
	{
		return;
	}
	const UKochStatusComponent* Status = Enemy->GetStatusComponent();
	if (FVector::Dist(Enemy->GetActorLocation(), Player->GetActorLocation()) > ZombieClawReach * Enemy->GetActorScale3D().Z || (Status && !Status->CanAttack()))
	{
		return; // he stepped back in time, or shot the claw away
	}
	Hurt(*Player, ClawDamage, Kind == EKochZombieKind::Bruiser ? 520.0f : 0.0f);
}

void UKochZombieComponent::Hurt(APawn& Player, float Damage, float Push) const
{
	AKochEnemyCharacter* Enemy = Zombie.Get();
	if (UKochPopulationSubsystem::IsPlayerShielded(this))
	{
		return;
	}
	const FVector Away = (Player.GetActorLocation() - Enemy->GetActorLocation()).GetSafeNormal2D();
	const FHitResult Hit(&Player, nullptr, Player.GetActorLocation(), -Away);
	UGameplayStatics::ApplyPointDamage(&Player, Damage, Away, Hit, Enemy->GetController(), Enemy, UKochMeleeDamageType::StaticClass());
	static const TCHAR* const Blows[] = {
		TEXT("/Game/KochSimulator/Combat/Audio/A_impactPunch_heavy_001.A_impactPunch_heavy_001"),
		TEXT("/Game/KochSimulator/Combat/Audio/A_impactPunch_heavy_002.A_impactPunch_heavy_002"),
		TEXT("/Game/KochSimulator/Combat/Audio/A_impactPunch_heavy_003.A_impactPunch_heavy_003") };
	if (USoundBase* Blow = LoadObject<USoundBase>(nullptr, Blows[FMath::RandHelper(UE_ARRAY_COUNT(Blows))]))
	{
		UGameplayStatics::PlaySoundAtLocation(this, Blow, Player.GetActorLocation());
	}
	if (ACharacter* Victim = Push > 0.0f ? Cast<ACharacter>(&Player) : nullptr)
	{
		Victim->LaunchCharacter(Away * Push + FVector(0.0, 0.0, 140.0), true, false);
	}
}
