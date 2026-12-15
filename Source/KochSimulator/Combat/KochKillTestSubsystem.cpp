// See KochKillTestSubsystem.h.

#include "Combat/KochKillTestSubsystem.h"
#include "AI/KochEnemyCharacter.h"
#include "AI/KochGuardSpawner.h"
#include "Combat/KochBallisticsSubsystem.h"
#include "Combat/KochGore.h"
#include "Combat/KochImpactEffects.h"
#include "Variant_Shooter/AI/ShooterNPC.h"
#include "Variant_Shooter/ShooterCharacter.h"
#include "ShooterWeapon.h"
#include "Weapons/KochGunFx.h"
#include "Weapons/KochInventoryComponent.h"
#include "Player/KochStanceComponent.h"
#include "Weapons/KochWeaponData.h"
#include "KochSimulator.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "TimerManager.h"
#include "UnrealClient.h"

namespace
{
	struct FKillCase
	{
		const TCHAR* Name;
		const TCHAR* Bone;    // aimed at
		const TCHAR* Weapon;  // weapon data asset
		float Distance;       // cm, hero's eyes to the target
		int32 MaxShots;       // KillTestShotInterval apart, until he is down
	};

	const TCHAR* KillTestRifle = TEXT("/Game/KochSimulator/Weapons/Data/DA_Weapon_AK.DA_Weapon_AK");
	const TCHAR* KillTestShotgun = TEXT("/Game/KochSimulator/Weapons/Data/DA_Weapon_Shotgun.DA_Weapon_Shotgun");

	const FKillCase KillCases[] =
	{
		{ TEXT("head"),    TEXT("head"),     KillTestRifle,   500.0f, 2 },
		{ TEXT("chest"),   TEXT("spine_03"), KillTestRifle,   500.0f, 8 },
		{ TEXT("stomach"), TEXT("spine_01"), KillTestRifle,   500.0f, 8 },
		{ TEXT("shotgun"), TEXT("spine_03"), KillTestShotgun, 250.0f, 3 },
		{ TEXT("leg"),     TEXT("calf_r"),   KillTestRifle,   500.0f, 12 },
		{ TEXT("arm"),     TEXT("upperarm_r"), KillTestShotgun, 250.0f, 4 },
		{ TEXT("gut"),     TEXT("spine_01"), KillTestShotgun, 200.0f, 3 },
	};

	constexpr float KillTestAutoStartDelay = 4.0f;  // s after the map starts (streaming, hero spawn)
	constexpr float KillTestSettleTime = 1.2f;      // s after his spawn: on his feet, gun in hand
	constexpr float KillTestTracerTime = 0.6f;      // s after the first guard's spawn: one tracer across the view
	constexpr float KillTestDrawTime = 2.5f;        // s for the hero to take the AK out of the case before the first case
	constexpr float KillTestShotInterval = 0.1f;    // s (600 rounds/min)
	constexpr float KillTestFirstHitGap = 0.5f;     // s after the first round: its flinch plays out
	constexpr float KillTestHitShot = 0.12f;        // s after the first round: screenshot of the flinch
	constexpr float KillTestWatchTime = 4.0f;       // s watched after death
	constexpr float KillTestLateTime = 2.0f;        // s after death: a body still fast after this twitches
	constexpr float KillTestCorpseWatchTime = 1.5f; // s after the first corpse shot
	constexpr float KillTestCorpseShotGap = 0.5f;   // s between the corpse shots
	const float KillTestScreenshots[] = { 0.05f, 0.3f, 0.8f, 1.5f, 3.5f }; // s after death
	const TCHAR* KillTestCorpseBones[] = { TEXT("spine_03"), TEXT("lowerarm_r") };
	const FName KillTestPelvis("pelvis");

	FAutoConsoleCommandWithWorld GKillTestCommand(
		TEXT("koch.KillTest"),
		TEXT("Kill self-test: shoots a guard ahead in the head, chest, stomach and with a shotgun, then his corpse; numbers in the log, screenshots to Saved/KillTest/."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UKochKillTestSubsystem* Test = World ? World->GetSubsystem<UKochKillTestSubsystem>() : nullptr)
			{
				Test->Start();
			}
		}));

	/** Fastest simulated body of Body (cm/s), its bone, and the lowest body centre. */
	float FastestBody(const USkeletalMeshComponent& Body, FName& OutBone, double& OutLowestZ)
	{
		float Fastest = 0.0f;
		OutLowestZ = TNumericLimits<double>::Max();
		for (const FBodyInstance* Instance : Body.Bodies)
		{
			if (!Instance || !Instance->IsValidBodyInstance())
			{
				continue;
			}
			const float Speed = static_cast<float>(Instance->GetUnrealWorldVelocity().Size());
			if (Speed > Fastest)
			{
				Fastest = Speed;
				OutBone = Body.GetBoneName(Instance->InstanceBoneIndex);
			}
			OutLowestZ = FMath::Min(OutLowestZ, Instance->GetUnrealWorldTransform().GetLocation().Z);
		}
		return Fastest;
	}

	USkeletalMeshComponent* GunOf(const AShooterNPC& Enemy)
	{
		const AShooterWeapon* Weapon = Enemy.GetWeapon();
		return Weapon ? Weapon->GetThirdPersonMesh() : nullptr;
	}
}

bool UKochKillTestSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return Super::ShouldCreateSubsystem(Outer);
#endif
}

bool UKochKillTestSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochKillTestSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (FParse::Param(FCommandLine::Get(), TEXT("killtest")))
	{
		bQuitWhenDone = FParse::Param(FCommandLine::Get(), TEXT("killtestquit"));
		// for a video: the hero fires his own AK (flash, recoil, tracers, hit marker) at guards who fight back; no screenshot stalls
		bRealFire = FParse::Param(FCommandLine::Get(), TEXT("killtestrealfire"));
		bNoShots = FParse::Param(FCommandLine::Get(), TEXT("killtestnoshots"));
		InWorld.GetTimerManager().SetTimer(AutoStartTimer, this, &UKochKillTestSubsystem::Start, KillTestAutoStartDelay, false);
	}
}

TStatId UKochKillTestSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UKochKillTestSubsystem, STATGROUP_Tickables);
}

void UKochKillTestSubsystem::Start()
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	AShooterCharacter* Character = Player ? Cast<AShooterCharacter>(Player->GetPawn()) : nullptr;
	if (!Character)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("KillTest: no player hero"));
		return;
	}
	Hero = Character;

	// the enemy: the command line's, else the one the level's first guard spawner uses
	EnemyClass = nullptr;
	FString ClassPath;
	if (FParse::Value(FCommandLine::Get(), TEXT("killtestclass="), ClassPath))
	{
		EnemyClass = LoadClass<AShooterNPC>(nullptr, *ClassPath);
	}
	for (TActorIterator<AKochGuardSpawner> It(GetWorld()); It && !EnemyClass; ++It)
	{
		EnemyClass = It->GuardClass.Get();
	}
	CorpseWeapon = LoadObject<UKochWeaponData>(nullptr, KillTestRifle);
	if (!EnemyClass || !CorpseWeapon)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("KillTest: no enemy class (%s) or no rifle data"), *GetNameSafe(EnemyClass));
		return;
	}

	// guards nearby may shoot back; the deaths, not the fight, are under test
	if (IConsoleVariable* God = IConsoleManager::Get().FindConsoleVariable(TEXT("koch.God")))
	{
		God->Set(1, ECVF_SetByCode);
	}
	if (IConsoleVariable* Blur = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlurQuality")))
	{
		SavedMotionBlur = Blur->GetInt();
		Blur->Set(0, ECVF_SetByCode);
	}
	Folder = FPaths::ProjectSavedDir() / TEXT("KillTest");
	Summary.Reset();
	Summary.Add(TEXT("case,shots,killed,dying_slowly,body_max_cms,body_max_bone,body_max_s,body_late_cms,body_end_cms,pelvis_travel_cm,pelvis_rise_cm,lowest_body_cm,push_along_shot_cms,gun_max_cms,gun_travel_cm,gun_end_height_cm,corpse_max_cms,corpse_max_bone,corpse_travel_cm"));
	CaseIndex = 0;
	bRunning = true;
	UE_LOG(LogKochSimulator, Display, TEXT("KillTest: started on %s, output %s"), *EnemyClass->GetName(), *Folder);
	// the screenshots show what the player sees: hands on the AK
	if (UKochInventoryComponent* Inventory = Character->GetInventory())
	{
		Inventory->SelectSlot(EKochItemSlot::Primary);
	}
	DrawTimeLeft = KillTestDrawTime;
}

void UKochKillTestSubsystem::StartCase()
{
	const FKillCase& Case = KillCases[CaseIndex];
	Stats = FCaseStats();
	Phase = EPhase::Settle;
	PhaseTime = 0.0f;
	NextShotTime = 0.0f;
	NextScreenshot = 0;
	CorpseShots = 0;
	// the same dice every run (slow deaths, voice picks, pellet spread)
	FMath::RandInit(1000 + CaseIndex);
	FMath::SRandInit(1000 + CaseIndex);
	CaseWeapon = LoadObject<UKochWeaponData>(nullptr, Case.Weapon);
	if (!CaseWeapon)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("KillTest %s: no weapon data %s"), Case.Name, Case.Weapon);
	}
	else
	{
		UE_LOG(LogKochSimulator, Display, TEXT("KillTest   %s: %s, %.0f damage x %d, push %.0f kg*cm/s per round, %.0f m"), Case.Name, *CaseWeapon->GetName(),
			CaseWeapon->Bullet.Damage, FMath::Max(CaseWeapon->Pellets, 1), CaseWeapon->Bullet.PhysicsImpulse, Case.Distance * 0.01f);
	}
	SpawnEnemy();
}

float UKochKillTestSubsystem::FindFloor(const FVector& At) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochKillTestFloor), false, Hero.Get());
	Params.AddIgnoredActor(Target.Get());
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, At, At - FVector(0.0, 0.0, 600.0), ECC_Visibility, Params))
	{
		return static_cast<float>(Hit.ImpactPoint.Z);
	}
	return static_cast<float>(At.Z - 160.0);
}

void UKochKillTestSubsystem::SpawnEnemy()
{
	AShooterCharacter* Character = Hero.Get();
	const FKillCase& Case = KillCases[CaseIndex];
	const FVector Eye = Character->GetPawnViewLocation();
	const double Yaw = Character->GetControlRotation().Yaw;
	const FVector At = Eye + FRotator(0.0, Yaw, 0.0).Vector() * Case.Distance;
	Floor = FindFloor(At);

	const AShooterNPC* Defaults = EnemyClass->GetDefaultObject<AShooterNPC>();
	const float HalfHeight = Defaults->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	const FTransform Spawn(FRotator(0.0, Yaw + 180.0, 0.0), FVector(At.X, At.Y, Floor + HalfHeight + 2.0));
	AShooterNPC* Enemy = GetWorld()->SpawnActorDeferred<AShooterNPC>(EnemyClass, Spawn, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!Enemy)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("KillTest %s: could not spawn %s"), Case.Name, *EnemyClass->GetName());
		return;
	}
	// no AI: he stands still, the same every run (real fire: he fights back)
	if (!bRealFire)
	{
		Enemy->AutoPossessAI = EAutoPossessAI::Disabled;
	}
	Enemy->FinishSpawning(Spawn);
	if (bRealFire && !Enemy->GetController())
	{
		Enemy->SpawnDefaultController();
	}
	Target = Enemy;

	// face him from the eyes
	if (APlayerController* Player = Cast<APlayerController>(Character->GetController()))
	{
		Player->SetControlRotation((Enemy->GetActorLocation() - Eye).Rotation());
	}

	// what on him takes part in physics: a kinematic part overlapping the ragdoll would throw it
	if (CaseIndex == 0)
	{
		TInlineComponentArray<UPrimitiveComponent*> Parts(Enemy);
		for (const UPrimitiveComponent* Part : Parts)
		{
			if (Part->IsCollisionEnabled())
			{
				UE_LOG(LogKochSimulator, Display, TEXT("KillTest   part %s (%s): collision %d, profile %s, physics state %d, mass %.1f kg"), *Part->GetName(),
					*Part->GetClass()->GetName(), static_cast<int32>(Part->GetCollisionEnabled()), *Part->GetCollisionProfileName().ToString(),
					Part->IsPhysicsStateCreated() ? 1 : 0, Part->IsPhysicsStateCreated() && Part->GetBodyInstance() ? Part->GetBodyInstance()->GetBodyMass() : 0.0f);
			}
		}
	}
}

void UKochKillTestSubsystem::Shoot(FName Bone, const UKochWeaponData& Data)
{
	AShooterCharacter* Character = Hero.Get();
	AShooterNPC* Enemy = Target.Get();
	UKochBallisticsSubsystem* Ballistics = GetWorld()->GetSubsystem<UKochBallisticsSubsystem>();
	if (!Character || !Enemy || !Ballistics)
	{
		return;
	}
	const USkeletalMeshComponent* Body = Enemy->GetMesh();
	const FVector Eye = Character->GetPawnViewLocation();
	const FVector Aim = Body->GetBoneIndex(Bone) != INDEX_NONE ? Body->GetSocketLocation(Bone) : Enemy->GetActorLocation();
	const FVector Direction = (Aim - Eye).GetSafeNormal();
	if (APlayerController* Player = Cast<APlayerController>(Character->GetController()))
	{
		Player->SetControlRotation(Direction.Rotation());
	}
	// real fire: one round from the hero's own AK down the sights (the shotgun cases stay simulated rounds)
	AShooterWeapon* Held = Character->GetInventory() ? Character->GetInventory()->GetHeldWeapon() : nullptr;
	if (bRealFire && Held && Data.Pellets <= 1)
	{
		Held->StartFiring();
		bReleaseTrigger = true;
		return;
	}
	FRandomStream Spread(CaseIndex * 100 + Stats.Shots + CorpseShots * 10);
	for (int32 Pellet = 0; Pellet < FMath::Max(Data.Pellets, 1); ++Pellet)
	{
		const FVector Dir = Data.Pellets > 1 ? Spread.VRandCone(Direction, FMath::DegreesToRadians(Data.PelletSpread)) : Direction;
		Ballistics->FireBullet(Data.Bullet, Eye, Dir, Character);
	}
}

void UKochKillTestSubsystem::OnDied()
{
	AShooterNPC* Enemy = Target.Get();
	const USkeletalMeshComponent* Body = Enemy->GetMesh();
	Stats.bKilled = true;
	Stats.bDyingSlowly = Enemy->IsDying();
	Stats.LowestBody = TNumericLimits<float>::Max();
	DeathPelvis = Body->GetSocketLocation(KillTestPelvis);
	const USkeletalMeshComponent* Gun = GunOf(*Enemy);
	DeathGun = Gun ? Gun->GetComponentLocation() : DeathPelvis;
	ShotDirection = Hero.IsValid() ? (DeathPelvis - Hero->GetPawnViewLocation()).GetSafeNormal2D() : FVector::ZeroVector;
	UE_LOG(LogKochSimulator, Display, TEXT("KillTest   %s: died after %d shots%s; body profile %s, gun %s profile %s simulating %d"),
		KillCases[CaseIndex].Name, Stats.Shots, Stats.bDyingSlowly ? TEXT(" (dying slowly)") : TEXT(""), *Body->GetCollisionProfileName().ToString(),
		*GetNameSafe(Gun), Gun ? *Gun->GetCollisionProfileName().ToString() : TEXT("-"), Gun && Gun->IsSimulatingPhysics() ? 1 : 0);
	Phase = EPhase::Watch;
	PhaseTime = 0.0f;
	NextScreenshot = 0; // also after a "hit" shot (-1)
	if (CaseIndex == 0)
	{
		LogRagdoll(*Body);
	}
	Measure();
}

void UKochKillTestSubsystem::LogRagdoll(const USkeletalMeshComponent& Body) const
{
	// once: what the ragdoll is made of (masses, damping, joint limits and drives); the numbers behind a stiff or exploding body
	float Total = 0.0f;
	for (const FBodyInstance* Instance : Body.Bodies)
	{
		if (Instance && Instance->IsValidBodyInstance())
		{
			Total += Instance->GetBodyMass();
			UE_LOG(LogKochSimulator, Display, TEXT("KillTest   body %-12s %5.2f kg, damping %.2f/%.2f, simulating %d, blend %.2f, CCD %d, depenetration %.0f"),
				*Body.GetBoneName(Instance->InstanceBoneIndex).ToString(), Instance->GetBodyMass(), Instance->LinearDamping, Instance->AngularDamping,
				Instance->IsInstanceSimulatingPhysics() ? 1 : 0, Instance->PhysicsBlendWeight, Instance->bUseCCD ? 1 : 0,
				Instance->GetOverrideMaxDepenetrationVelocity() ? Instance->GetMaxDepenetrationVelocity() : -1.0f);
		}
	}
	for (const FConstraintInstance* Joint : Body.Constraints)
	{
		if (!Joint)
		{
			continue;
		}
		const FAngularDriveConstraint& Drive = Joint->ProfileInstance.AngularDrive;
		UE_LOG(LogKochSimulator, Display, TEXT("KillTest   joint %-12s -> %-12s swing1 %d/%3.0f swing2 %d/%3.0f twist %d/%3.0f, drive slerp %d/%d %.0f, twist %d %.0f, projection %d, soft cone %d"),
			*Joint->ConstraintBone2.ToString(), *Joint->ConstraintBone1.ToString(),
			static_cast<int32>(Joint->GetAngularSwing1Motion()), Joint->GetAngularSwing1Limit(),
			static_cast<int32>(Joint->GetAngularSwing2Motion()), Joint->GetAngularSwing2Limit(),
			static_cast<int32>(Joint->GetAngularTwistMotion()), Joint->GetAngularTwistLimit(),
			static_cast<int32>(Drive.AngularDriveMode.GetValue()), Drive.SlerpDrive.bEnablePositionDrive ? 1 : 0, Drive.SlerpDrive.Stiffness,
			Drive.TwistDrive.bEnablePositionDrive ? 1 : 0, Drive.TwistDrive.Stiffness, Joint->IsProjectionEnabled() ? 1 : 0,
			Joint->ProfileInstance.ConeLimit.bSoftConstraint ? 1 : 0);
	}
	UE_LOG(LogKochSimulator, Display, TEXT("KillTest   ragdoll %s: %d bodies, %.1f kg, %d joints, mesh scale %s, anim mode %d, paused %d"),
		*GetNameSafe(Body.GetPhysicsAsset()), Body.Bodies.Num(), Total, Body.Constraints.Num(), *Body.GetComponentScale().ToCompactString(),
		static_cast<int32>(Body.GetAnimationMode()), Body.bPauseAnims ? 1 : 0);
}

void UKochKillTestSubsystem::Measure()
{
	const AShooterNPC* Enemy = Target.Get();
	const USkeletalMeshComponent* Body = Enemy ? Enemy->GetMesh() : nullptr;
	if (!Body)
	{
		return;
	}
	FName Bone;
	double LowestZ = 0.0;
	const float Fastest = FastestBody(*Body, Bone, LowestZ);
	const FVector Pelvis = Body->GetSocketLocation(KillTestPelvis);

	if (Phase == EPhase::CorpseWatch)
	{
		if (Fastest > Stats.CorpseMaxSpeed)
		{
			Stats.CorpseMaxSpeed = Fastest;
			Stats.CorpseMaxBone = Bone;
		}
		Stats.CorpseTravel = FMath::Max(Stats.CorpseTravel, static_cast<float>(FVector::Dist(Pelvis, CorpsePelvis)));
		return;
	}

	// the first moments frame by frame: where a jump in speed comes from
	if (PhaseTime <= 0.6f)
	{
		const USkeletalMeshComponent* Gun = GunOf(*Enemy);
		UE_LOG(LogKochSimulator, Display, TEXT("KillTest     t %.3f: fastest %-10s %5.0f cm/s, pelvis v %s at %s, gun v %5.0f at %s, anim %s"), PhaseTime,
			*Bone.ToString(), Fastest, *Body->GetPhysicsLinearVelocity(KillTestPelvis).ToCompactString(), *(Pelvis - DeathPelvis).ToCompactString(),
			Gun && Gun->IsSimulatingPhysics() ? Gun->GetPhysicsLinearVelocity().Size() : 0.0, Gun ? *(Gun->GetComponentLocation() - DeathGun).ToCompactString() : TEXT("-"),
			*GetNameSafe(Body->GetSingleNodeInstance() ? Body->GetSingleNodeInstance()->GetAnimationAsset() : nullptr));
	}
	if (Fastest > Stats.MaxBodySpeed)
	{
		Stats.MaxBodySpeed = Fastest;
		Stats.MaxBodyBone = Bone;
		Stats.MaxBodyTime = PhaseTime;
	}
	if (PhaseTime >= KillTestLateTime)
	{
		Stats.LateBodySpeed = FMath::Max(Stats.LateBodySpeed, Fastest);
	}
	Stats.EndSpeed = Fastest;
	Stats.LowestBody = FMath::Min(Stats.LowestBody, static_cast<float>(LowestZ - Floor));
	Stats.PelvisTravel = FMath::Max(Stats.PelvisTravel, static_cast<float>(FVector::Dist2D(Pelvis, DeathPelvis)));
	Stats.PelvisRise = FMath::Max(Stats.PelvisRise, static_cast<float>(Pelvis.Z - DeathPelvis.Z));
	if (PhaseTime <= 0.15f && Body->GetBodyInstance(KillTestPelvis))
	{
		Stats.PushAlongShot = FMath::Max(Stats.PushAlongShot, static_cast<float>(Body->GetPhysicsLinearVelocity(KillTestPelvis) | ShotDirection));
	}

	if (const USkeletalMeshComponent* Gun = GunOf(*Enemy))
	{
		if (Gun->IsSimulatingPhysics())
		{
			Stats.GunMaxSpeed = FMath::Max(Stats.GunMaxSpeed, static_cast<float>(Gun->GetPhysicsLinearVelocity().Size()));
		}
		Stats.GunTravel = FMath::Max(Stats.GunTravel, static_cast<float>(FVector::Dist2D(Gun->GetComponentLocation(), DeathGun)));
		Stats.GunEndHeight = static_cast<float>(Gun->GetComponentLocation().Z - Floor);
	}
}

void UKochKillTestSubsystem::Screenshot(const TCHAR* Label, bool bShowUI)
{
	const FKillCase& Case = KillCases[CaseIndex];
	const FString File = Folder / FString::Printf(TEXT("%02d_%s_%s.png"), CaseIndex, Case.Name, Label);
	if (!bNoShots)
	{
		FScreenshotRequest::RequestScreenshot(File, bShowUI, /*bAddFilenameSuffix*/ false);
	}

	int32 Decals = 0, Pools = 0, RecentFX = 0;
	if (const UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>())
	{
		Impacts->GetStats(Decals, Pools, RecentFX);
	}
	const AShooterNPC* Enemy = Target.Get();
	const USkeletalMeshComponent* Body = Enemy ? Enemy->GetMesh() : nullptr;
	const USkeletalMeshComponent* Gun = Enemy ? GunOf(*Enemy) : nullptr;
	const UKochGoreSubsystem* Gore = GetWorld()->GetSubsystem<UKochGoreSubsystem>();
	UE_LOG(LogKochSimulator, Display, TEXT("KillTest   shot %s: pelvis %s from death, gun %s from death, decals %d, pools %d, FX last second %d, gibs %d, pieces %d"),
		*FPaths::GetBaseFilename(File), Body ? *(Body->GetSocketLocation(KillTestPelvis) - DeathPelvis).ToCompactString() : TEXT("-"),
		Gun ? *(Gun->GetComponentLocation() - DeathGun).ToCompactString() : TEXT("-"), Decals, Pools, RecentFX,
		Gore ? Gore->GetNumGibs() : -1, Gore ? Gore->GetNumPieces() : -1);
}

void UKochKillTestSubsystem::Tick(float DeltaTime)
{
	if (!Hero.IsValid())
	{
		Finish(TEXT("hero gone"));
		return;
	}
	if (bReleaseTrigger)
	{
		// one round per Shoot: the trigger goes up the frame after
		if (AShooterWeapon* Held = Hero->GetInventory() ? Hero->GetInventory()->GetHeldWeapon() : nullptr)
		{
			Held->StopFiring();
		}
		bReleaseTrigger = false;
	}
	if (DrawTimeLeft > 0.0f)
	{
		DrawTimeLeft -= DeltaTime;
		if (DrawTimeLeft <= 0.0f)
		{
			if (UKochStanceComponent* Stance = bRealFire ? Hero->FindComponentByClass<UKochStanceComponent>() : nullptr)
			{
				Stance->StartAim();
			}
			StartCase();
		}
		return;
	}
	AShooterNPC* Enemy = Target.Get();
	if (!Enemy)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("KillTest %s: target gone"), KillCases[CaseIndex].Name);
		EndCase();
		return;
	}
	PhaseTime += DeltaTime;
	const FKillCase& Case = KillCases[CaseIndex];

	switch (Phase)
	{
	case EPhase::Settle:
		// one slow tracer across the view, caught on its first frame (a screenshot stalls the next one): do tracers draw?
		if (CaseIndex == 0 && NextScreenshot == 0 && PhaseTime >= KillTestTracerTime && Hero.IsValid())
		{
			UKochGunFxSubsystem* GunFx = GetWorld()->GetSubsystem<UKochGunFxSubsystem>();
			if (GunFx && GunFx->GetDefaults())
			{
				const FRotator View = Hero->GetControlRotation();
				const FVector Right = FRotationMatrix(View).GetUnitAxis(EAxis::Y);
				GunFx->SpawnTracer(*GunFx->GetDefaults(), Hero->GetPawnViewLocation() + View.Vector() * 500.0f - Right * 250.0f, Right, 3000.0f, Enemy);
			}
			NextScreenshot = 1;
		}
		else if (NextScreenshot == 1 && PhaseTime >= KillTestTracerTime + 0.03f && !FScreenshotRequest::IsScreenshotRequested())
		{
			Screenshot(TEXT("tracer"), /*bShowUI*/ true);
			NextScreenshot = 2;
		}
		if (PhaseTime >= KillTestSettleTime)
		{
			NextScreenshot = 0;
			Phase = EPhase::Shooting;
			PhaseTime = 0.0f;
			NextShotTime = 0.0f;
		}
		break;

	case EPhase::Shooting:
		if (Enemy->IsDead())
		{
			OnDied();
			break;
		}
		// the first hit's reaction (a flinch where it went in), before the next round
		if (Stats.Shots == 1 && NextScreenshot == 0 && PhaseTime >= KillTestHitShot && !FScreenshotRequest::IsScreenshotRequested())
		{
			Screenshot(TEXT("hit"), /*bShowUI*/ true); // with the HUD: the hit marker
			NextScreenshot = -1;
		}
		if (PhaseTime >= NextShotTime)
		{
			if (Stats.Shots >= Case.MaxShots || !CaseWeapon)
			{
				UE_LOG(LogKochSimulator, Warning, TEXT("KillTest %s: not dead after %d shots"), Case.Name, Stats.Shots);
				EndCase();
				return;
			}
			Shoot(Case.Bone, *CaseWeapon);
			++Stats.Shots;
			NextShotTime += Stats.Shots == 1 ? KillTestFirstHitGap : KillTestShotInterval;
		}
		break;

	case EPhase::Watch:
		Measure();
		if (NextScreenshot < UE_ARRAY_COUNT(KillTestScreenshots) && PhaseTime >= KillTestScreenshots[NextScreenshot]
			&& !FScreenshotRequest::IsScreenshotRequested())
		{
			Screenshot(*FString::Printf(TEXT("t%03d"), FMath::RoundToInt32(KillTestScreenshots[NextScreenshot] * 100.0f)));
			++NextScreenshot;
		}
		if (PhaseTime >= KillTestWatchTime)
		{
			CorpsePelvis = Enemy->GetMesh()->GetSocketLocation(KillTestPelvis);
			Phase = EPhase::CorpseWatch;
			PhaseTime = 0.0f;
		}
		break;

	case EPhase::CorpseWatch:
		if (CorpseShots < UE_ARRAY_COUNT(KillTestCorpseBones) && PhaseTime >= CorpseShots * KillTestCorpseShotGap)
		{
			Shoot(KillTestCorpseBones[CorpseShots], *CorpseWeapon);
			++CorpseShots;
		}
		Measure();
		if (NextScreenshot == UE_ARRAY_COUNT(KillTestScreenshots) && PhaseTime >= KillTestCorpseWatchTime - 0.3f && !FScreenshotRequest::IsScreenshotRequested())
		{
			Screenshot(TEXT("t999_corpse"));
			++NextScreenshot;
		}
		if (PhaseTime >= KillTestCorpseWatchTime)
		{
			EndCase();
		}
		break;
	}
}

void UKochKillTestSubsystem::EndCase()
{
	const FKillCase& Case = KillCases[CaseIndex];
	const float Lowest = Stats.bKilled ? Stats.LowestBody : 0.0f;
	UE_LOG(LogKochSimulator, Display, TEXT("KillTest %-8s shots %d%s | body max %4.0f cm/s (%s at %.2f s), after %.0f s %3.0f, end %3.0f | pelvis travel %3.0f cm, rise %3.0f cm | lowest body %3.0f cm | push along shot %4.0f cm/s | gun max %4.0f cm/s, travel %3.0f cm, ends %3.0f cm up | corpse shots: max %4.0f cm/s (%s), travel %3.0f cm"),
		Case.Name, Stats.Shots, !Stats.bKilled ? TEXT(" NOT KILLED") : (Stats.bDyingSlowly ? TEXT(" slow") : TEXT("")),
		Stats.MaxBodySpeed, *Stats.MaxBodyBone.ToString(), Stats.MaxBodyTime, KillTestLateTime, Stats.LateBodySpeed, Stats.EndSpeed,
		Stats.PelvisTravel, Stats.PelvisRise, Lowest, Stats.PushAlongShot, Stats.GunMaxSpeed, Stats.GunTravel, Stats.GunEndHeight,
		Stats.CorpseMaxSpeed, *Stats.CorpseMaxBone.ToString(), Stats.CorpseTravel);
	Summary.Add(FString::Printf(TEXT("%s,%d,%d,%d,%.0f,%s,%.2f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%s,%.0f"), Case.Name, Stats.Shots,
		Stats.bKilled ? 1 : 0, Stats.bDyingSlowly ? 1 : 0, Stats.MaxBodySpeed, *Stats.MaxBodyBone.ToString(), Stats.MaxBodyTime, Stats.LateBodySpeed,
		Stats.EndSpeed, Stats.PelvisTravel, Stats.PelvisRise, Lowest, Stats.PushAlongShot, Stats.GunMaxSpeed, Stats.GunTravel, Stats.GunEndHeight,
		Stats.CorpseMaxSpeed, *Stats.CorpseMaxBone.ToString(), Stats.CorpseTravel));

	if (AShooterNPC* Enemy = Target.Get())
	{
		if (AShooterWeapon* Weapon = Enemy->GetWeapon())
		{
			Weapon->Destroy();
		}
		Enemy->Destroy();
	}
	Target.Reset();

	if (++CaseIndex >= UE_ARRAY_COUNT(KillCases))
	{
		Finish(TEXT("done"));
		return;
	}
	StartCase();
}

void UKochKillTestSubsystem::Finish(const TCHAR* Reason)
{
	bRunning = false;
	if (IConsoleVariable* Blur = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlurQuality")); Blur && SavedMotionBlur >= 0)
	{
		Blur->Set(SavedMotionBlur, ECVF_SetByCode);
	}
	const FString File = Folder / TEXT("summary.csv");
	FFileHelper::SaveStringToFile(FString::Join(Summary, TEXT("\n")), *File);
	UE_LOG(LogKochSimulator, Display, TEXT("KillTest: %s, summary %s"), Reason, *File);
	if (bQuitWhenDone)
	{
		// a few frames so the last screenshot is written
		FTimerHandle Quit;
		GetWorld()->GetTimerManager().SetTimer(Quit, []() { FPlatformMisc::RequestExit(false, TEXT("KillTest")); }, 0.5f, false);
	}
}
