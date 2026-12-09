// Copyright Epic Games, Inc. All Rights Reserved.


#include "ShooterWeapon.h"
#include "Kismet/KismetMathLibrary.h"
#include "Engine/World.h"
#include "ShooterProjectile.h"
#include "ShooterWeaponHolder.h"
#include "Components/SceneComponent.h"
#include "TimerManager.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/Character.h"
#include "GameFramework/DamageType.h"
#include "CollisionQueryParams.h"
#include "KochKillFeedSubsystem.h"
#include "KochSimulator.h"
#include "Sound/SoundBase.h"
#include "Combat/KochBallisticsSubsystem.h"
#include "Components/PointLightComponent.h"
#include "Weapons/KochGunAudio.h"
#include "Weapons/KochWeaponPickups.h"
#include "ShooterNPC.h"

AShooterWeapon::AShooterWeapon()
{
	PrimaryActorTick.bCanEverTick = true;

	// create the root
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	// create the first person mesh
	FirstPersonMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("First Person Mesh"));
	FirstPersonMesh->SetupAttachment(RootComponent);

	FirstPersonMesh->SetCollisionProfileName(FName("NoCollision"));
	FirstPersonMesh->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
	FirstPersonMesh->bOnlyOwnerSee = true;

	// create the third person mesh
	ThirdPersonMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Third Person Mesh"));
	ThirdPersonMesh->SetupAttachment(RootComponent);

	ThirdPersonMesh->SetCollisionProfileName(FName("NoCollision"));
	ThirdPersonMesh->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::WorldSpaceRepresentation);
	ThirdPersonMesh->bOwnerNoSee = true;

	// muzzle flash light: off until a shot, no shadows (it lives for a few frames)
	MuzzleLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("Muzzle Light"));
	MuzzleLight->SetupAttachment(FirstPersonMesh);
	MuzzleLight->SetIntensityUnits(ELightUnits::Candelas);
	MuzzleLight->SetIntensity(700.0f);
	MuzzleLight->SetAttenuationRadius(900.0f);
	MuzzleLight->SetLightColor(FLinearColor(1.0f, 0.72f, 0.42f));
	MuzzleLight->SetCastShadows(false);
	MuzzleLight->SetVisibility(false);
}

void AShooterWeapon::BeginPlay()
{
	Super::BeginPlay();

	// subscribe to the owner's destroyed delegate
	GetOwner()->OnDestroyed.AddDynamic(this, &AShooterWeapon::OnOwnerDestroyed);

	// cast the weapon owner
	WeaponOwner = Cast<IShooterWeaponHolder>(GetOwner());
	PawnOwner = Cast<APawn>(GetOwner());

	// data-driven guns take their values from the data asset; the rest keep their Blueprint values
	ApplyWeaponData();

	// fill the first ammo clip
	CurrentBullets = MagazineSize;
	if (WeaponData)
	{
		ReserveAmmo = WeaponData->HasLimitedReserve() ? FMath::Min(WeaponData->StartingReserve, WeaponData->MaxReserve) : WeaponData->StartingReserve;
	}

	// an AI holder's gun can be taken from the body (UKochWeaponPickupSubsystem)
	if (AShooterNPC* NPC = Cast<AShooterNPC>(GetOwner()))
	{
		NPC->OnPawnDeath.AddDynamic(this, &AShooterWeapon::OnHolderDied);
	}

	// attach the meshes to the owner
	WeaponOwner->AttachWeaponMeshes(this);

	if (ThirdPersonModel)
	{
		UStaticMeshComponent* Model = NewObject<UStaticMeshComponent>(this);
		Model->SetStaticMesh(ThirdPersonModel);
		Model->SetCollisionProfileName(FName("NoCollision"));
		Model->SetOwnerNoSee(true);
		Model->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::WorldSpaceRepresentation);
		Model->SetupAttachment(ThirdPersonMesh);
		Model->SetRelativeTransform(ThirdPersonModelTransform);
		Model->RegisterComponent();
		ThirdPersonMesh->SetVisibility(false, false);
	}

	// the muzzle socket name is Blueprint data, so the light can only be placed now
	MuzzleLight->AttachToComponent(FirstPersonMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, MuzzleSocketName);
}

void AShooterWeapon::EndPlay(EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	// clear the refire and reload timers
	GetWorld()->GetTimerManager().ClearTimer(RefireTimer);
	GetWorld()->GetTimerManager().ClearTimer(ReloadTimer);
	GetWorld()->GetTimerManager().ClearTimer(MuzzleFlashTimer);
}

void AShooterWeapon::OnOwnerDestroyed(AActor* DestroyedActor)
{
	// ensure this weapon is destroyed when the owner is destroyed
	Destroy();
}

void AShooterWeapon::ActivateWeapon(const FName& OwnerTag)
{
	// save the owner tag for perception noise detection
	NoiseOwnerTag = OwnerTag;

	// unhide this weapon
	SetActorHiddenInGame(false);

	// notify the owner
	WeaponOwner->OnWeaponActivated(this);
}

void AShooterWeapon::DeactivateWeapon()
{
	// ensure we're no longer firing this weapon while deactivated; a holstered weapon drops its reload, burst and queued shot
	StopFiring();
	bShotQueued = false;
	BurstShotsLeft = 0;
	bRefireLooping = false;
	GetWorld()->GetTimerManager().ClearTimer(RefireTimer);
	GetWorld()->GetTimerManager().ClearTimer(ReloadTimer);
	bReloading = false;

	// hide the weapon
	SetActorHiddenInGame(true);

	// notify the owner
	WeaponOwner->OnWeaponDeactivated(this);
}

void AShooterWeapon::ApplyWeaponData()
{
	if (!WeaponData)
	{
		FireMode = bFullAuto ? EKochFireMode::Auto : EKochFireMode::Semi;
		return;
	}

	const UKochWeaponData& Data = *WeaponData;
	MagazineSize = Data.MagazineSize;
	ReloadTime = Data.ReloadTime;
	RefireRate = Data.GetRefireInterval();
	BurstCount = Data.BurstCount;
	bUseBallistics = true;
	BulletSpec = Data.Bullet;
	Recoil = Data.Recoil;
	AimVariance = Data.HipSpread;
	ShotLoudness = Data.ShotLoudness;
	ShotNoiseRange = Data.ShotNoiseRange;
	ProjectilesPerShot = Data.Pellets;
	PelletSpread = Data.PelletSpread;

	// empty asset fields keep what the Blueprint has
	if (Data.Sounds.Reload) { ReloadSound = Data.Sounds.Reload; }
	if (Data.FireMontage) { FiringMontage = Data.FireMontage; }
	if (Data.ReloadMontage) { ReloadMontage = Data.ReloadMontage; }
	if (Data.FirstPersonAnimClass) { FirstPersonAnimInstanceClass = Data.FirstPersonAnimClass; }
	if (Data.ThirdPersonAnimClass) { ThirdPersonAnimInstanceClass = Data.ThirdPersonAnimClass; }
	if (Data.KillFeedIcon) { KillFeedIcon = Data.KillFeedIcon; }

	FireModeIndex = 0;
	FireMode = Data.FireModes.Num() > 0 ? Data.FireModes[0] : (bFullAuto ? EKochFireMode::Auto : EKochFireMode::Semi);
	bFullAuto = FireMode == EKochFireMode::Auto;
}

bool AShooterWeapon::CycleFireMode()
{
	if (!WeaponData || WeaponData->FireModes.Num() < 2)
	{
		return false;
	}

	// the selector is moved with the trigger released
	StopFiring();
	FireModeIndex = (FireModeIndex + 1) % WeaponData->FireModes.Num();
	FireMode = WeaponData->FireModes[FireModeIndex];
	bFullAuto = FireMode == EKochFireMode::Auto;
	PlayHandlingSound(WeaponData->Sounds.Selector);
	return true;
}

void AShooterWeapon::PlayHandlingSound(USoundBase* Sound) const
{
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, ThirdPersonMesh->GetComponentLocation(), FRotator::ZeroRotator,
			1.0f, 1.0f, 0.0f, nullptr, nullptr, PawnOwner);
	}
}

void AShooterWeapon::StartFiring()
{
	// raise the firing flag
	bIsFiring = true;

	// tube magazine: the trigger stops the loading and fires what is already in
	if (bReloading && CurrentBullets > 0 && WeaponData && WeaponData->bReloadOneByOne)
	{
		CancelReload();
	}

	// no round to fire: the hammer falls on nothing. Every press is heard; the reload is already running or starts now.
	if (bReloading || CurrentBullets <= 0)
	{
		if (WeaponData)
		{
			PlayHandlingSound(WeaponData->Sounds.DryFire);
		}
		StartReload();
		return;
	}

	// a burst in progress finishes as it is; a new pull starts the next one
	if (BurstShotsLeft > 0)
	{
		return;
	}
	BurstShotsLeft = FireMode == EKochFireMode::Burst ? BurstCount : 0;

	// on the press frame if the bolt is back; a press inside the cyclic interval waits for it instead of being lost
	const float Wait = RefireRate - (GetWorld()->GetTimeSeconds() - TimeOfLastShot);
	if (Wait <= 0.0f)
	{
		Fire();
	}
	else if (!bShotQueued)
	{
		bShotQueued = true;
		bRefireLooping = false;
		GetWorld()->GetTimerManager().SetTimer(RefireTimer, this, &AShooterWeapon::FireQueuedShot, Wait, false);
	}
}

void AShooterWeapon::StopFiring()
{
	// lower the firing flag
	bIsFiring = false;

	// a queued press and a running burst still complete; full auto stops with the trigger
	if (!bShotQueued && BurstShotsLeft <= 0)
	{
		GetWorld()->GetTimerManager().ClearTimer(RefireTimer);
		bRefireLooping = false;
	}
}

void AShooterWeapon::FireQueuedShot()
{
	bShotQueued = false;

	// player guns: semi and burst fire the press even if the button is already up; auto only while it is held.
	// AI guns (no data) only while their holder still wants to shoot, as before.
	if (bIsFiring || (WeaponData && FireMode != EKochFireMode::Auto))
	{
		Fire();
	}
}

void AShooterWeapon::Fire()
{
	if (bReloading)
	{
		BurstShotsLeft = 0;
		return;
	}

	FTimerManager& Timers = GetWorld()->GetTimerManager();

	// empty magazine (a reload was cancelled by holstering): reload instead of firing
	if (CurrentBullets <= 0)
	{
		BurstShotsLeft = 0;
		bRefireLooping = false;
		Timers.ClearTimer(RefireTimer);
		StartReload();
		return;
	}

	// fire a projectile at the target
	FireProjectile(WeaponOwner->GetWeaponTargetLocation());

	// update the time of our last shot
	TimeOfLastShot = GetWorld()->GetTimeSeconds();

	// make noise so the AI perception system can hear us
	MakeNoise(ShotLoudness, PawnOwner, PawnOwner->GetActorLocation(), ShotNoiseRange, NoiseOwnerTag);

	// FireProjectile may have emptied the magazine and started the reload, which ends any burst
	const bool bBurstGoesOn = FireMode == EKochFireMode::Burst && --BurstShotsLeft > 0;
	const bool bAutoGoesOn = FireMode == EKochFireMode::Auto && bIsFiring;
	if (!bReloading && (bBurstGoesOn || bAutoGoesOn))
	{
		// looping timer: the timer manager keeps the exact cadence (several rounds inside one long frame), so the
		// rate is the data's at any frame rate instead of each interval rounding up to the next frame
		if (!bRefireLooping)
		{
			bRefireLooping = true;
			Timers.SetTimer(RefireTimer, this, &AShooterWeapon::Fire, RefireRate, true);
		}
	}
	else
	{
		BurstShotsLeft = 0;

		// semi-auto (and the end of a burst / auto string): the cooldown notification lets AI holders fire again
		bRefireLooping = false;
		Timers.SetTimer(RefireTimer, this, &AShooterWeapon::FireCooldownExpired, RefireRate, false);
	}
}

void AShooterWeapon::FireCooldownExpired()
{
	// notify the owner
	WeaponOwner->OnSemiWeaponRefire();
}

void AShooterWeapon::FireProjectile(const FVector& TargetLocation)
{
	if (bUseBallistics)
	{
		// player: simulated bullet (drop, penetration, hit zones)
		FireBullet(TargetLocation);
	}
	else
	{
		// get the projectile transform
		const FTransform ProjectileTransform = CalculateProjectileSpawnTransform(TargetLocation);
		
		// spawn the projectile(s): shotguns fire several pellets spread in a cone around the aim direction
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SpawnParams.TransformScaleMethod = ESpawnActorScaleMethod::OverrideRootScale;
		SpawnParams.Owner = GetOwner();
		SpawnParams.Instigator = PawnOwner;

		const FVector AimDir = ProjectileTransform.GetRotation().GetForwardVector();
		const FVector EyeLocation = PawnOwner->GetPawnViewLocation();
		const FVector EyeDir = (TargetLocation - EyeLocation).GetSafeNormal();
		for (int32 Pellet = 0; Pellet < ProjectilesPerShot; ++Pellet)
		{
			if (bHitscan)
			{
				const bool bSpread = ProjectilesPerShot > 1 && PelletSpread > 0.0f;
				FireHitscan(EyeLocation, bSpread ? FMath::VRandCone(EyeDir, FMath::DegreesToRadians(PelletSpread)) : EyeDir);
				continue;
			}

			FTransform PelletTransform = ProjectileTransform;
			if (ProjectilesPerShot > 1 && PelletSpread > 0.0f)
			{
				PelletTransform.SetRotation(FMath::VRandCone(AimDir, FMath::DegreesToRadians(PelletSpread)).ToOrientationQuat());
			}
			if (AShooterProjectile* Projectile = GetWorld()->SpawnActor<AShooterProjectile>(ProjectileClass, PelletTransform, SpawnParams))
			{
				Projectile->SetNoiseTag(NoiseOwnerTag);
				Projectile->SetSourceWeapon(this);
			}
		}
	}

	// shot sound at the world-space muzzle; the owner drives per-shooter concurrency (one voice per gun).
	// Data-driven guns: close + mechanical + a tail chosen by the space around the shooter.
	UKochGunAudioSubsystem* GunAudio = WeaponData ? GetWorld()->GetSubsystem<UKochGunAudioSubsystem>() : nullptr;
	if (GunAudio && WeaponData->Sounds.Close)
	{
		GunAudio->PlayShot(WeaponData->Sounds, ThirdPersonMesh->GetSocketLocation(MuzzleSocketName), PawnOwner);
	}
	else if (FireSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, FireSound, ThirdPersonMesh->GetSocketLocation(MuzzleSocketName), FRotator::ZeroRotator,
			1.0f, 1.0f, 0.0f, nullptr, nullptr, PawnOwner);
	}

	// play the firing montage
	WeaponOwner->PlayFiringMontage(FiringMontage);

	if (MuzzleFlashTime > 0.0f)
	{
		MuzzleLight->SetVisibility(true);
		GetWorld()->GetTimerManager().SetTimer(MuzzleFlashTimer, this, &AShooterWeapon::EndMuzzleFlash, MuzzleFlashTime, false);
	}

	// add recoil
	if (bUseBallistics)
	{
		WeaponOwner->AddWeaponKick(Recoil);
	}
	else
	{
		WeaponOwner->AddWeaponRecoil(FiringRecoil);
	}

	// eject the spent case
	EjectShell();

	// consume bullets
	--CurrentBullets;

	// update the weapon HUD
	WeaponOwner->UpdateWeaponHUD(CurrentBullets, MagazineSize);

	// if the magazine is empty, stop the burst and reload
	if (CurrentBullets <= 0)
	{
		StartReload();
	}
}

void AShooterWeapon::FireHitscan(const FVector& Start, const FVector& Direction)
{
	// WorldDynamic = the projectile sphere's object type, so the same things stop a hitscan shot (walls, pawn capsules).
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochHitscan), false, this);
	Params.AddIgnoredActor(PawnOwner);
	FHitResult Hit;
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Direction * HitscanRange, ECC_WorldDynamic, Params))
	{
		return;
	}
	UE_LOG(LogKochSimulator, Verbose, TEXT("Hitscan %s hit %s (%s) at %.0f cm"), *GetNameSafe(PawnOwner),
		*GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), Hit.Distance);

	const AShooterProjectile* Bullet = ProjectileClass ? ProjectileClass->GetDefaultObject<AShooterProjectile>() : nullptr;
	ACharacter* Victim = Cast<ACharacter>(Hit.GetActor());
	if (Victim && Bullet)
	{
		float Damage = Bullet->GetHitDamage();
		// capsule hits carry no bone: a shot line passing through the head counts as a headshot
		const USkeletalMeshComponent* VictimMesh = Victim->GetMesh();
		const FName HeadBone = UKochKillFeedSubsystem::HeadshotBone;
		if (VictimMesh && VictimMesh->DoesSocketExist(HeadBone)
			&& FMath::PointDistToLine(VictimMesh->GetSocketLocation(HeadBone), Direction, Start) <= HeadshotRadius * Victim->GetActorScale3D().Z)
		{
			Hit.BoneName = HeadBone;
		}
		if (Hit.BoneName == HeadBone)
		{
			Damage *= HeadshotDamageMultiplier;
		}
		UGameplayStatics::ApplyPointDamage(Victim, Damage, Direction, Hit, PawnOwner->GetController(), this, Bullet->GetHitDamageType());
	}
	else if (UPrimitiveComponent* Component = Hit.GetComponent(); Component && Component->IsSimulatingPhysics())
	{
		Component->AddImpulseAtLocation(Direction * 100.0f, Hit.ImpactPoint);
	}
}

void AShooterWeapon::FireBullet(const FVector& TargetLocation)
{
	UKochBallisticsSubsystem* Ballistics = GetWorld()->GetSubsystem<UKochBallisticsSubsystem>();
	if (!Ballistics || !PawnOwner)
	{
		return;
	}

	FVector Start = FirstPersonMesh->GetSocketLocation(MuzzleSocketName);

	// a muzzle pushed through a wall must not shoot past it: fire from the eyes instead
	FVector EyeLocation;
	FRotator EyeRotation;
	PawnOwner->GetActorEyesViewPoint(EyeLocation, EyeRotation);

	FHitResult Blocked;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(KochMuzzleCheck), true, PawnOwner);
	if (GetWorld()->LineTraceSingleByChannel(Blocked, EyeLocation, Start, Koch::BulletChannel, Params))
	{
		Start = EyeLocation;
	}

	// spread = (resting spread + heat from recent shots) x the holder's stance; heat cools between shots
	const float SinceLastShot = GetWorld()->GetTimeSeconds() - TimeOfLastShot;
	SpreadHeat = FMath::Max(0.0f, SpreadHeat - Recoil.SpreadCoolRate * SinceLastShot);
	const float Spread = (AimVariance + SpreadHeat) * WeaponOwner->GetWeaponSpreadScale();
	SpreadHeat = FMath::Min(Recoil.MaxSpreadHeat, SpreadHeat + Recoil.SpreadPerShot);

	FVector Direction = (TargetLocation - Start).GetSafeNormal();
	if (Spread > 0.0f)
	{
		Direction = FMath::VRandCone(Direction, FMath::DegreesToRadians(Spread));
	}

	// shotgun: every pellet is its own simulated bullet (drop, penetration, hit zones) in a cone around the aimed line
	const float PelletCone = ProjectilesPerShot > 1 ? FMath::DegreesToRadians(PelletSpread) : 0.0f;
	for (int32 Pellet = 0; Pellet < ProjectilesPerShot; ++Pellet)
	{
		const FVector PelletDirection = PelletCone > 0.0f ? FMath::VRandCone(Direction, PelletCone) : Direction;
		Ballistics->FireBullet(BulletSpec, Start, PelletDirection, PawnOwner, NoiseOwnerTag);
	}
}

FVector AShooterWeapon::GetSightLocation() const
{
	return FirstPersonMesh->GetSocketTransform(MuzzleSocketName).TransformPosition(SightOffset);
}

void AShooterWeapon::EndMuzzleFlash()
{
	MuzzleLight->SetVisibility(false);
}

void AShooterWeapon::StartReload()
{
	if (bReloading || CurrentBullets >= MagazineSize)
	{
		return;
	}

	// out of spare rounds: nothing to load (the press already clicked)
	if (HasLimitedReserve() && ReserveAmmo <= 0)
	{
		return;
	}
	bReloading = true;

	// a burst in progress ends; the trigger has to be pulled again after the reload
	bIsFiring = false;
	bShotQueued = false;
	BurstShotsLeft = 0;
	bRefireLooping = false;
	GetWorld()->GetTimerManager().ClearTimer(RefireTimer);
	WeaponOwner->OnWeaponReloadStep(this, EKochReloadStep::Started);

	// tube magazine: bring the port up, then one round at a time (ReloadTime each)
	if (WeaponData && WeaponData->bReloadOneByOne)
	{
		GetWorld()->GetTimerManager().SetTimer(ReloadTimer, this, &AShooterWeapon::ReloadOneRound,
			FMath::Max(WeaponData->ReloadStartTime + ReloadTime, 0.01f), false);
		return;
	}

	if (ReloadSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, ReloadSound, ThirdPersonMesh->GetComponentLocation());
	}
	WeaponOwner->PlayFiringMontage(ReloadMontage);
	GetWorld()->GetTimerManager().SetTimer(ReloadTimer, this, &AShooterWeapon::FinishReload, ReloadTime, false);
}

void AShooterWeapon::FinishReload()
{
	bReloading = false;
	const int32 Missing = MagazineSize - CurrentBullets;
	const int32 Loaded = HasLimitedReserve() ? FMath::Min(Missing, ReserveAmmo) : Missing;
	CurrentBullets += Loaded;
	if (HasLimitedReserve())
	{
		ReserveAmmo -= Loaded;
	}
	WeaponOwner->OnWeaponReloadStep(this, EKochReloadStep::Ended);
	BroadcastAmmo();
}

void AShooterWeapon::ReloadOneRound()
{
	if (CurrentBullets < MagazineSize && (!HasLimitedReserve() || ReserveAmmo > 0))
	{
		++CurrentBullets;
		if (HasLimitedReserve())
		{
			--ReserveAmmo;
		}
		PlayHandlingSound(WeaponData ? WeaponData->Sounds.ReloadRound.Get() : nullptr);
		WeaponOwner->OnWeaponReloadStep(this, EKochReloadStep::RoundIn);
		BroadcastAmmo();
	}

	// full, or nothing left to load: done; else the next round
	if (CurrentBullets >= MagazineSize || (HasLimitedReserve() && ReserveAmmo <= 0))
	{
		bReloading = false;
		WeaponOwner->OnWeaponReloadStep(this, EKochReloadStep::Ended);
		return;
	}
	GetWorld()->GetTimerManager().SetTimer(ReloadTimer, this, &AShooterWeapon::ReloadOneRound, ReloadTime, false);
}

void AShooterWeapon::CancelReload()
{
	if (!bReloading)
	{
		return;
	}
	bReloading = false;
	GetWorld()->GetTimerManager().ClearTimer(ReloadTimer);
	WeaponOwner->OnWeaponReloadStep(this, EKochReloadStep::Ended);
}

void AShooterWeapon::BroadcastAmmo() const
{
	// a put-away gun (ammo picked up for it) must not overwrite the counter of the one in hand
	if (!IsHidden())
	{
		WeaponOwner->UpdateWeaponHUD(CurrentBullets, MagazineSize);
	}
	WeaponOwner->UpdateReserveAmmo(this, ReserveAmmo, HasLimitedReserve());
}

int32 AShooterWeapon::AddReserveAmmo(int32 Rounds)
{
	if (!HasLimitedReserve() || Rounds <= 0)
	{
		return 0;
	}
	const int32 Taken = FMath::Min(Rounds, WeaponData->MaxReserve - ReserveAmmo);
	if (Taken > 0)
	{
		ReserveAmmo += Taken;
		BroadcastAmmo();
	}
	return FMath::Max(Taken, 0);
}

void AShooterWeapon::SetAmmo(int32 InMagazine, int32 InReserve)
{
	CurrentBullets = FMath::Clamp(InMagazine, 0, MagazineSize);
	ReserveAmmo = HasLimitedReserve() ? FMath::Clamp(InReserve, 0, WeaponData->MaxReserve) : FMath::Max(InReserve, 0);
	BroadcastAmmo();
}

void AShooterWeapon::OnHolderDied()
{
	if (bDropped)
	{
		return;
	}
	bDropped = true;
	if (UKochWeaponPickupSubsystem* Pickups = GetWorld()->GetSubsystem<UKochWeaponPickupSubsystem>())
	{
		Pickups->RegisterDrop(this);
	}
}

void AShooterWeapon::EjectShell()
{
	if (!ShellMesh || !PawnOwner)
	{
		return;
	}

	// eject in view space so it reads right whatever the weapon mesh orientation: out to the right, a little up
	const FRotator ViewRot = PawnOwner->GetController() ? PawnOwner->GetController()->GetControlRotation() : PawnOwner->GetActorRotation();
	const FRotationMatrix View(ViewRot);
	const FVector Forward = View.GetUnitAxis(EAxis::X);
	const FVector Right = View.GetUnitAxis(EAxis::Y);
	const FVector Up = View.GetUnitAxis(EAxis::Z);
	const FVector Muzzle = FirstPersonMesh->GetSocketLocation(MuzzleSocketName);
	const FVector Loc = Muzzle + Forward * ShellEjectOffset.X + Right * ShellEjectOffset.Y + Up * ShellEjectOffset.Z;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AStaticMeshActor* Shell = GetWorld()->SpawnActor<AStaticMeshActor>(Loc, ViewRot + FRotator(0.0f, 90.0f, 90.0f), SpawnParams);
	if (!Shell)
	{
		return;
	}
	Shell->SetLifeSpan(ShellLifeSpan);
	UStaticMeshComponent* Mesh = Shell->GetStaticMeshComponent();
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetStaticMesh(ShellMesh);
	Mesh->SetWorldScale3D(ShellScale);
	Mesh->SetCollisionProfileName(FName("PhysicsActor"));
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);        // never trips the player
	Mesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Mesh->SetCastShadow(false);
	Mesh->SetSimulatePhysics(true);
	Mesh->SetMassOverrideInKg(NAME_None, 0.01f, true);
	const FVector Velocity = Right * FMath::FRandRange(0.8f, 1.2f) * ShellEjectSpeed.X
		+ Up * FMath::FRandRange(0.8f, 1.2f) * ShellEjectSpeed.Y
		- Forward * FMath::FRandRange(0.0f, 60.0f) + PawnOwner->GetVelocity();
	Mesh->SetPhysicsLinearVelocity(Velocity);
	Mesh->SetPhysicsAngularVelocityInDegrees(FMath::VRand() * FMath::FRandRange(400.0f, 1200.0f));
}

FTransform AShooterWeapon::CalculateProjectileSpawnTransform(const FVector& TargetLocation) const
{
	// find the muzzle location
	const FVector MuzzleLoc = FirstPersonMesh->GetSocketLocation(MuzzleSocketName);

	// calculate the spawn location ahead of the muzzle
	const FVector SpawnLoc = MuzzleLoc + ((TargetLocation - MuzzleLoc).GetSafeNormal() * MuzzleOffset);

	// find the aim rotation vector while applying some variance to the target 
	const FRotator AimRot = UKismetMathLibrary::FindLookAtRotation(SpawnLoc, TargetLocation + (UKismetMathLibrary::RandomUnitVector() * AimVariance));

	// return the built transform
	return FTransform(AimRot, SpawnLoc, FVector::OneVector);
}

const TSubclassOf<UAnimInstance>& AShooterWeapon::GetFirstPersonAnimInstanceClass() const
{
	return FirstPersonAnimInstanceClass;
}

const TSubclassOf<UAnimInstance>& AShooterWeapon::GetThirdPersonAnimInstanceClass() const
{
	return ThirdPersonAnimInstanceClass;
}
