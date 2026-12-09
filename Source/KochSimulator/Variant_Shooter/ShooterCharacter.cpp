// Copyright Epic Games, Inc. All Rights Reserved.


#include "ShooterCharacter.h"
#include "KochEnemyCharacter.h"
#include "KochKillFeedSubsystem.h"
#include "ShooterWeapon.h"
#include "EnhancedInputComponent.h"
#include "Components/InputComponent.h"
#include "Components/PawnNoiseEmitterComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Camera/CameraComponent.h"
#include "TimerManager.h"
#include "ShooterGameMode.h"
#include "Animation/AnimInstance.h"
#include "Player/KochRecoilComponent.h"
#include "Player/KochStanceComponent.h"
#include "Player/KochViewMotionComponent.h"
#include "Player/KochHurtFeedbackComponent.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarKochGod(TEXT("koch.God"), 0, TEXT("1 = the player takes no damage (testing)."));

AShooterCharacter::AShooterCharacter()
{
	// create the noise emitter component
	PawnNoiseEmitter = CreateDefaultSubobject<UPawnNoiseEmitterComponent>(TEXT("Pawn Noise Emitter"));

	// weapon handling and stance (Source/KochSimulator/Player)
	RecoilComponent = CreateDefaultSubobject<UKochRecoilComponent>(TEXT("Recoil"));
	StanceComponent = CreateDefaultSubobject<UKochStanceComponent>(TEXT("Stance"));
	ViewMotionComponent = CreateDefaultSubobject<UKochViewMotionComponent>(TEXT("View Motion"));

	// configure movement
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 600.0f, 0.0f);
}

void AShooterCharacter::BeginPlay()
{
	Super::BeginPlay();

	// reset HP to max
	CurrentHP = MaxHP;

	// remember the unarmed anim classes for holstering
	UnarmedFirstPersonAnimClass = GetFirstPersonMesh()->GetAnimClass();
	UnarmedThirdPersonAnimClass = GetMesh()->GetAnimClass();

	// update the HUD
	OnDamaged.Broadcast(1.0f);
}

void AShooterCharacter::EndPlay(EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	// clear the respawn timer
	GetWorld()->GetTimerManager().ClearTimer(RespawnTimer);
}

void AShooterCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	// base class handles move, aim and jump inputs
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	// Set up action bindings
	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		// Firing
		EnhancedInputComponent->BindAction(FireAction, ETriggerEvent::Started, this, &AShooterCharacter::DoStartFiring);
		EnhancedInputComponent->BindAction(FireAction, ETriggerEvent::Completed, this, &AShooterCharacter::DoStopFiring);

		// Switch weapon
		EnhancedInputComponent->BindAction(SwitchWeaponAction, ETriggerEvent::Triggered, this, &AShooterCharacter::DoSwitchWeapon);

		// Draw / holster and reload
		EnhancedInputComponent->BindAction(DrawWeaponAction, ETriggerEvent::Started, this, &AShooterCharacter::DoToggleWeapon);
		EnhancedInputComponent->BindAction(ReloadAction, ETriggerEvent::Started, this, &AShooterCharacter::DoReload);
		EnhancedInputComponent->BindAction(SpawnCompanionAction, ETriggerEvent::Started, this, &AShooterCharacter::DoSpawnCompanion);

		// aim, sprint, crouch
		StanceComponent->SetupInput(EnhancedInputComponent);
	}

}

float AShooterCharacter::TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	// ignore if already dead
	if (CurrentHP <= 0.0f)
	{
		return 0.0f;
	}

	// testing aid: "koch.God 1" keeps the player at full health, e.g. to watch an enemy fight
	if (CVarKochGod.GetValueOnGameThread() != 0 && IsPlayerControlled())
	{
		return 0.0f;
	}

	// KOCH enemies scale their damage per difficulty (see FKochEnemyTuning::DamageScale)
	if (const AKochEnemyCharacter* Enemy = Cast<AKochEnemyCharacter>(DamageCauser ? DamageCauser->GetInstigator() : nullptr))
	{
		Damage *= Enemy->GetActiveTuning().DamageScale;
	}

	// Reduce HP
	CurrentHP -= Damage;
	UKochHurtFeedbackComponent::NotifyDamaged(this, Damage, DamageEvent, EventInstigator, DamageCauser, FMath::Max(0.0f, CurrentHP / MaxHP));

	// Have we depleted HP?
	if (CurrentHP <= 0.0f)
	{
		UKochKillFeedSubsystem::ReportDeath(this, DamageEvent, EventInstigator, DamageCauser); // before Die(): still possessed, so named as the player
		Die();
	}

	// update the HUD
	OnDamaged.Broadcast(FMath::Max(0.0f, CurrentHP / MaxHP));

	return Damage;
}

void AShooterCharacter::DoAim(float Yaw, float Pitch)
{
	// only route inputs if the character is not dead
	if (!IsDead())
	{
		// slower while zoomed in, so the on-screen turn speed stays the same
		const float LookScale = StanceComponent->GetLookScale();
		Super::DoAim(Yaw * LookScale, Pitch * LookScale);
	}
}

void AShooterCharacter::DoMove(float Right, float Forward)
{
	// only route inputs if the character is not dead
	if (!IsDead())
	{
		Super::DoMove(Right, Forward);
	}
}

void AShooterCharacter::DoJumpStart()
{
	// only route inputs if the character is not dead
	if (!IsDead())
	{
		Super::DoJumpStart();
	}
}

void AShooterCharacter::DoJumpEnd()
{
	// only route inputs if the character is not dead
	if (!IsDead())
	{
		Super::DoJumpEnd();
	}
}

void AShooterCharacter::DoStartFiring()
{
	// fire the current weapon
	if (CurrentWeapon && !bWeaponHolstered && !IsDead())
	{
		CurrentWeapon->StartFiring();
	}
}

void AShooterCharacter::DoStopFiring()
{
	// stop firing the current weapon
	if (CurrentWeapon && !IsDead())
	{
		CurrentWeapon->StopFiring();
	}
}

void AShooterCharacter::DoSwitchWeapon()
{
	// ensure we have at least two weapons two switch between
	if (OwnedWeapons.Num() > 1 && !bWeaponHolstered && !IsDead())
	{
		// deactivate the old weapon
		CurrentWeapon->DeactivateWeapon();

		// find the index of the current weapon in the owned list
		int32 WeaponIndex = OwnedWeapons.Find(CurrentWeapon);

		// is this the last weapon?
		if (WeaponIndex == OwnedWeapons.Num() - 1)
		{
			// loop back to the beginning of the array
			WeaponIndex = 0;
		}
		else {
			// select the next weapon index
			++WeaponIndex;
		}

		// set the new weapon as current
		CurrentWeapon = OwnedWeapons[WeaponIndex];

		// activate the new weapon
		CurrentWeapon->ActivateWeapon(PlayerTag);
	}
}

void AShooterCharacter::DoToggleWeapon()
{
	if (IsDead())
	{
		return;
	}
	if (!CurrentWeapon)
	{
		if (StarterWeaponClass)
		{
			bWeaponHolstered = false;
			AddWeaponClass(StarterWeaponClass);
		}
		return;
	}
	bWeaponHolstered = !bWeaponHolstered;
	if (bWeaponHolstered)
	{
		CurrentWeapon->DeactivateWeapon();
	}
	else
	{
		CurrentWeapon->ActivateWeapon(PlayerTag);
	}
	StanceComponent->SetWeaponReady(HasWeaponDrawn());
}

void AShooterCharacter::DoReload()
{
	if (CurrentWeapon && !bWeaponHolstered && !IsDead())
	{
		CurrentWeapon->StartReload();
	}
}

void AShooterCharacter::DoSpawnCompanion()
{
	CompanionClasses.Remove(nullptr);
	if (CompanionClasses.Num() == 0 || IsDead())
	{
		return;
	}
	const TSubclassOf<APawn> CompanionClass = CompanionClasses[NextCompanion % CompanionClasses.Num()];
	NextCompanion = (NextCompanion + 1) % CompanionClasses.Num();

	// 2.5 m ahead on the ground, facing the player
	const FVector Fwd = FVector(GetActorForwardVector().X, GetActorForwardVector().Y, 0.0f).GetSafeNormal();
	const FVector Ahead = GetActorLocation() + Fwd * 250.0f;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CompanionSpawn), false, this);
	const bool bGround = GetWorld()->LineTraceSingleByChannel(Hit, Ahead + FVector(0, 0, 200), Ahead - FVector(0, 0, 500), ECC_Visibility, Params);
	const FVector Loc = (bGround ? Hit.ImpactPoint : Ahead) + FVector(0, 0, 92.0f);   // capsule half height + skin

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	if (APawn* Companion = GetWorld()->SpawnActor<APawn>(CompanionClass, Loc, (-Fwd).Rotation(), SpawnParams))
	{
		Companions.RemoveAll([](const TWeakObjectPtr<APawn>& C) { return !C.IsValid(); });
		Companions.Add(Companion);
		while (Companions.Num() > MaxCompanions)
		{
			Companions[0]->Destroy();
			Companions.RemoveAt(0);
		}
	}
}

void AShooterCharacter::AttachWeaponMeshes(AShooterWeapon* Weapon)
{
	const FAttachmentTransformRules AttachmentRule(EAttachmentRule::SnapToTarget, false);

	// attach the weapon actor
	Weapon->AttachToActor(this, AttachmentRule);

	// attach the weapon meshes
	Weapon->GetFirstPersonMesh()->AttachToComponent(GetFirstPersonMesh(), AttachmentRule, FirstPersonWeaponSocket);
	Weapon->GetThirdPersonMesh()->AttachToComponent(GetMesh(), AttachmentRule, FirstPersonWeaponSocket);
	
}

void AShooterCharacter::PlayFiringMontage(UAnimMontage* Montage)
{
	// fire and reload montages on both perspectives (the weapon anim BPs carry the montage slot)
	if (!Montage)
	{
		return;
	}
	if (UAnimInstance* FirstPersonAnim = GetFirstPersonMesh()->GetAnimInstance())
	{
		FirstPersonAnim->Montage_Play(Montage);
	}
	if (UAnimInstance* ThirdPersonAnim = GetMesh()->GetAnimInstance())
	{
		ThirdPersonAnim->Montage_Play(Montage);
	}
}

void AShooterCharacter::AddWeaponRecoil(float Recoil)
{
	// apply the recoil as pitch input
	AddControllerPitchInput(Recoil);
}

void AShooterCharacter::AddWeaponKick(const FKochRecoilSpec& RecoilSpec)
{
	RecoilComponent->AddKick(RecoilSpec);
	StanceComponent->NotifyFired();
	ViewMotionComponent->NotifyFired();
}

float AShooterCharacter::GetWeaponSpreadScale() const
{
	return StanceComponent->GetSpreadScale();
}

void AShooterCharacter::UpdateWeaponHUD(int32 CurrentAmmo, int32 MagazineSize)
{
	OnBulletCountUpdated.Broadcast(MagazineSize, CurrentAmmo);
}

FVector AShooterCharacter::GetWeaponTargetLocation()
{
	// trace ahead from the camera viewpoint
	FHitResult OutHit;

	const FVector Start = GetFirstPersonCameraComponent()->GetComponentLocation();
	const FVector End = Start + (GetFirstPersonCameraComponent()->GetForwardVector() * MaxAimDistance);

	FCollisionQueryParams QueryParams;
	QueryParams.AddIgnoredActor(this);

	GetWorld()->LineTraceSingleByChannel(OutHit, Start, End, ECC_Visibility, QueryParams);

	// return either the impact point or the trace end
	return OutHit.bBlockingHit ? OutHit.ImpactPoint : OutHit.TraceEnd;
}

void AShooterCharacter::AddWeaponClass(const TSubclassOf<AShooterWeapon>& WeaponClass)
{
	// do we already own this weapon?
	AShooterWeapon* OwnedWeapon = FindWeaponOfType(WeaponClass);

	if (!OwnedWeapon)
	{
		// spawn the new weapon
		FActorSpawnParameters SpawnParams;
		SpawnParams.Owner = this;
		SpawnParams.Instigator = this;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SpawnParams.TransformScaleMethod = ESpawnActorScaleMethod::MultiplyWithRoot;

		AShooterWeapon* AddedWeapon = GetWorld()->SpawnActor<AShooterWeapon>(WeaponClass, GetActorTransform(), SpawnParams);

		if (AddedWeapon)
		{
			// add the weapon to the owned list
			OwnedWeapons.Add(AddedWeapon);

			// if we have an existing weapon, deactivate it
			if (CurrentWeapon)
			{
				CurrentWeapon->DeactivateWeapon();
			}

			// switch to the new weapon
			CurrentWeapon = AddedWeapon;
			CurrentWeapon->ActivateWeapon(PlayerTag);
		}
	}
}

void AShooterCharacter::OnWeaponActivated(AShooterWeapon* Weapon)
{
	// any activation (draw, pickup, switch) puts the weapon in hand
	bWeaponHolstered = false;
	StanceComponent->SetWeaponReady(true);
	ViewMotionComponent->SetWeapon(Weapon);

	// update the bullet counter
	OnBulletCountUpdated.Broadcast(Weapon->GetMagazineSize(), Weapon->GetBulletCount());

	// set the character mesh AnimInstances
	GetFirstPersonMesh()->SetAnimInstanceClass(Weapon->GetFirstPersonAnimInstanceClass());
	GetMesh()->SetAnimInstanceClass(Weapon->GetThirdPersonAnimInstanceClass());
}

void AShooterCharacter::OnWeaponDeactivated(AShooterWeapon* Weapon)
{
	// holstered: back to the unarmed poses and an empty ammo counter
	if (bWeaponHolstered)
	{
		ViewMotionComponent->SetWeapon(nullptr);
		GetFirstPersonMesh()->SetAnimInstanceClass(UnarmedFirstPersonAnimClass);
		GetMesh()->SetAnimInstanceClass(UnarmedThirdPersonAnimClass);
		OnBulletCountUpdated.Broadcast(0, 0);
	}
}

void AShooterCharacter::OnSemiWeaponRefire()
{
	// unused
}

AShooterWeapon* AShooterCharacter::FindWeaponOfType(TSubclassOf<AShooterWeapon> WeaponClass) const
{
	// check each owned weapon
	for (AShooterWeapon* Weapon : OwnedWeapons)
	{
		if (Weapon->IsA(WeaponClass))
		{
			return Weapon;
		}
	}

	// weapon not found
	return nullptr;

}

void AShooterCharacter::Die()
{
	// deactivate the weapon
	if (IsValid(CurrentWeapon))
	{
		CurrentWeapon->DeactivateWeapon();
	}
	StanceComponent->SetWeaponReady(false);
	ViewMotionComponent->SetWeapon(nullptr);

	// increment the team score
	if (AShooterGameMode* GM = Cast<AShooterGameMode>(GetWorld()->GetAuthGameMode()))
	{
		GM->IncrementTeamScore(TeamByte);
	}

	// grant the death tag to the character
	Tags.Add(DeathTag);
		
	// stop character movement
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();

	// disable collision
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// disable controls
	DisableInput(nullptr);

	// reset the bullet counter UI
	OnBulletCountUpdated.Broadcast(0, 0);

	// call the BP handler
	BP_OnDeath();

	// schedule character respawn
	GetWorld()->GetTimerManager().SetTimer(RespawnTimer, this, &AShooterCharacter::OnRespawn, RespawnTime, false);
}

void AShooterCharacter::OnRespawn()
{
	// destroy the character to force the PC to respawn
	Destroy();
}

bool AShooterCharacter::IsDead() const
{
	// the character is dead if their current HP drops to zero
	return CurrentHP <= 0.0f;
}

void AShooterCharacter::SetTeam(uint8 Team)
{
	TeamByte = Team;
}
