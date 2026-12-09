// Copyright Epic Games, Inc. All Rights Reserved.


#include "Variant_Shooter/AI/ShooterNPC.h"
#include "ShooterWeapon.h"
#include "AIController.h"
#include "Components/SkeletalMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "Kismet/KismetMathLibrary.h"
#include "Engine/World.h"
#include "ShooterGameMode.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "Combat/KochHealthComponent.h"
#include "Combat/KochHitReactionComponent.h"
#include "Combat/KochKillFeedSubsystem.h"
#include "Combat/KochStatusComponent.h"

AShooterNPC::AShooterNPC()
{
	// names kept from AKochGuard: BP_KochGuard's saved component data still applies
	HealthComponent = CreateDefaultSubobject<UKochHealthComponent>(TEXT("Health"));
	HitReactionComponent = CreateDefaultSubobject<UKochHitReactionComponent>(TEXT("Hit Reaction"));
	StatusComponent = CreateDefaultSubobject<UKochStatusComponent>(TEXT("Status"));

	// the knee buckle is a crouch
	GetCharacterMovement()->GetNavAgentPropertiesRef().bCanCrouch = true;
}

void AShooterNPC::BeginPlay()
{
	Super::BeginPlay();

	if (!bMaxHealthSet)
	{
		SetMaxHealth(CurrentHP > 0.0f ? CurrentHP : 100.0f, false);
	}
	StatusComponent->OnStatusChanged.AddUniqueDynamic(this, &AShooterNPC::HandleStatusChanged);

	// spawn the weapon
	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.Instigator = this;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	Weapon = GetWorld()->SpawnActor<AShooterWeapon>(WeaponClass, GetActorTransform(), SpawnParams);
}

void AShooterNPC::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	GetWorld()->GetTimerManager().ClearTimer(KneeBuckleTimer);
}

void AShooterNPC::SetMaxHealth(float NewMaxHealth, bool bKeepFraction)
{
	if (bIsDead)
	{
		return;
	}
	HealthComponent->SetMaxHealth(NewMaxHealth, bKeepFraction);
	CurrentHP = HealthComponent->GetHealth();
	bMaxHealthSet = true;
}

bool AShooterNPC::IsBlinded() const
{
	return StatusComponent->IsBlinded();
}

float AShooterNPC::TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (bIsDead)
	{
		// the bullet already pushed the body; a frozen corpse must show it
		if (UKochCorpseSubsystem* Corpses = GetWorld()->GetSubsystem<UKochCorpseSubsystem>())
		{
			Corpses->WakeCorpse(this);
		}
		return 0.0f;
	}

	FKochDamageInfo Info;
	const float Applied = HealthComponent->HandleDamage(Damage, DamageEvent, EventInstigator, &Info);
	if (Applied <= 0.0f)
	{
		return 0.0f;
	}
	CurrentHP = HealthComponent->GetHealth();
	HitReactionComponent->PlayWoundEffects(Info);

	if (Info.bKilled)
	{
		KillingHit = Info;
		UKochKillFeedSubsystem::ReportDeath(this, EventInstigator, DamageCauser, Info.IsHeadshot());
		Die();
	}
	else
	{
		ReactToHit(Info);
	}

	return Applied;
}

void AShooterNPC::ReactToHit(const FKochDamageInfo& Info)
{
	HitReactionComponent->PlayHitReaction(Info);
	StatusComponent->Stagger(HitReactionComponent->GetStaggerTime(Info));

	if (Info.Zone == EKochHitZone::Leg && KneeBuckleTime > 0.0f && !bIsCrouched && CanCrouch())
	{
		// shot in the leg: the knee gives, he drops low and can only limp (crouch speed) until it holds again
		StopAIMovement();
		Crouch();
		bKneeBuckled = true;
		GetWorld()->GetTimerManager().SetTimer(KneeBuckleTimer, this, &AShooterNPC::EndKneeBuckle, KneeBuckleTime, false);
	}
}

void AShooterNPC::EndKneeBuckle()
{
	if (bKneeBuckled && !bIsDead)
	{
		UnCrouch();
	}
	bKneeBuckled = false;
}

void AShooterNPC::HandleStatusChanged(UKochStatusComponent* Status)
{
	if (bIsDead)
	{
		return;
	}

	if (!Status->CanAttack())
	{
		StopShooting();
	}

	const bool bBlinded = Status->IsBlinded();
	if (bBlinded != bWasBlinded)
	{
		bWasBlinded = bBlinded;
		if (bBlinded)
		{
			// eyes burning: stops dead, coughs, cannot aim
			StopAIMovement();
			HitReactionComponent->StartBlindReaction();
		}
		else
		{
			HitReactionComponent->StopBlindReaction();
		}
	}
}

void AShooterNPC::PrepareForTakedown(float Duration)
{
	StopShooting();
	StopAIMovement();
	StatusComponent->Stagger(Duration);
	GetCharacterMovement()->StopMovementImmediately();
}

void AShooterNPC::StopAIMovement() const
{
	if (AAIController* AI = Cast<AAIController>(GetController()))
	{
		AI->StopMovement();
	}
}

void AShooterNPC::AttachWeaponMeshes(AShooterWeapon* WeaponToAttach)
{
	const FAttachmentTransformRules AttachmentRule(EAttachmentRule::SnapToTarget, false);

	// attach the weapon actor
	WeaponToAttach->AttachToActor(this, AttachmentRule);

	// attach the weapon meshes
	WeaponToAttach->GetFirstPersonMesh()->AttachToComponent(GetFirstPersonMesh(), AttachmentRule, FirstPersonWeaponSocket);
	WeaponToAttach->GetThirdPersonMesh()->AttachToComponent(GetMesh(), AttachmentRule, ThirdPersonWeaponSocket);
}

void AShooterNPC::PlayFiringMontage(UAnimMontage* Montage)
{
	// unused
}

void AShooterNPC::AddWeaponRecoil(float Recoil)
{
	// unused
}

void AShooterNPC::UpdateWeaponHUD(int32 CurrentAmmo, int32 MagazineSize)
{
	// unused
}

FVector AShooterNPC::GetWeaponTargetLocation()
{
	// start aiming from the camera location
	const FVector AimSource = GetFirstPersonCameraComponent()->GetComponentLocation();

	FVector AimDir, AimTarget = FVector::ZeroVector;

	// do we have an aim target?
	if (CurrentAimTarget)
	{
		// target the actor location
		AimTarget = CurrentAimTarget->GetActorLocation();

		// apply a vertical offset to target head/feet
		AimTarget.Z += FMath::RandRange(MinAimOffsetZ, MaxAimOffsetZ);

		// get the aim direction and apply randomness in a cone
		AimDir = (AimTarget - AimSource).GetSafeNormal();
		AimDir = UKismetMathLibrary::RandomUnitVectorInConeInDegrees(AimDir, AimVarianceHalfAngle);


	} else {

		// no aim target, so just use the camera facing
		AimDir = UKismetMathLibrary::RandomUnitVectorInConeInDegrees(GetFirstPersonCameraComponent()->GetForwardVector(), AimVarianceHalfAngle);

	}

	// calculate the unobstructed aim target location
	AimTarget = AimSource + (AimDir * AimRange);

	// run a visibility trace to see if there's obstructions
	FHitResult OutHit;

	FCollisionQueryParams QueryParams;
	QueryParams.AddIgnoredActor(this);

	GetWorld()->LineTraceSingleByChannel(OutHit, AimSource, AimTarget, ECC_Visibility, QueryParams);

	// return either the impact point or the trace end
	return OutHit.bBlockingHit ? OutHit.ImpactPoint : OutHit.TraceEnd;
}

void AShooterNPC::AddWeaponClass(const TSubclassOf<AShooterWeapon>& InWeaponClass)
{
	// unused
}

void AShooterNPC::OnWeaponActivated(AShooterWeapon* InWeapon)
{
	// unused
}

void AShooterNPC::OnWeaponDeactivated(AShooterWeapon* InWeapon)
{
	// unused
}

void AShooterNPC::OnSemiWeaponRefire()
{
	// are we still shooting?
	if (bIsShooting && Weapon)
	{
		// fire the weapon
		Weapon->StartFiring();
	}
}

void AShooterNPC::Die()
{
	// ignore if already dead
	if (bIsDead)
	{
		return;
	}

	// raise the dead flag
	bIsDead = true;

	// grant the death tags: the template's, and the corpse contract (the body stays; UKochCorpseSubsystem caps them)
	Tags.AddUnique(DeathTag);
	Tags.AddUnique(Koch::CorpseTag);

	StatusComponent->ClearAll();
	GetWorld()->GetTimerManager().ClearTimer(KneeBuckleTimer);

	// call the delegate
	OnPawnDeath.Broadcast();

	// increment the team score
	if (AShooterGameMode* GM = Cast<AShooterGameMode>(GetWorld()->GetAuthGameMode()))
	{
		GM->IncrementTeamScore(TeamByte);
	}

	// disable capsule collision
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// stop movement for good: a capsule without collision would otherwise fall out of the world and take the body with it
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->StopActiveMovement();
	GetCharacterMovement()->DisableMovement();
	GetCharacterMovement()->SetComponentTickEnabled(false);

	StartDeathPhysics();
}

void AShooterNPC::StartDeathPhysics()
{
	if (Weapon)
	{
		StopShooting();

		// the gun falls out of the dead hand
		USkeletalMeshComponent* Gun = Weapon->GetThirdPersonMesh();
		Gun->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
		Gun->SetCollisionProfileName(FName("PhysicsActor"));
		Gun->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		Gun->SetSimulatePhysics(true);
	}

	HitReactionComponent->StartDeath(KillingHit);
}

void AShooterNPC::StartShooting(AActor* ActorToShoot)
{
	// save the aim target
	CurrentAimTarget = ActorToShoot;

	if (bIsDead || !Weapon || !StatusComponent->CanAttack())
	{
		return;
	}

	// raise the flag
	bIsShooting = true;

	// signal the weapon
	Weapon->StartFiring();
}

void AShooterNPC::StopShooting()
{
	// lower the flag
	bIsShooting = false;

	// signal the weapon
	if (Weapon)
	{
		Weapon->StopFiring();
	}
}
