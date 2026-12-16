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
#include "BrainComponent.h"
#include "Combat/KochDamageTypes.h"
#include "Engine/DamageEvents.h"
#include "Combat/KochDyingComponent.h"
#include "Combat/KochGore.h"
#include "Combat/KochHealthComponent.h"
#include "Combat/KochHitReactionComponent.h"
#include "Combat/KochKillFeel.h"
#include "Combat/KochKillFeedSubsystem.h"
#include "Combat/KochStatusComponent.h"
#include "Combat/KochVoice.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/BodyInstance.h"

namespace
{
	/** s after a drop before the gun touches bodies again: out of the hand and on the floor by then. */
	constexpr float GunClearTime = 0.8f;
	/** A gun overlapping something is eased out at this speed (cm/s), never thrown. */
	constexpr float GunMaxDepenetration = 40.0f;
}

namespace
{
	/** Seconds bending down to take a dropped gun. */
	constexpr float NPCPickupTime = 0.7f;

	/** Bone prefix below which an arm hit counts as a hand hit (forearm, hand, fingers). */
	const TCHAR* NPCForearmPrefix = TEXT("lowerarm");

	bool NPCBoneUnder(const USkeletalMeshComponent* Body, FName Bone, const TCHAR* Prefix)
	{
		for (FName Current = Bone; !Current.IsNone(); Current = Body ? Body->GetParentBone(Current) : NAME_None)
		{
			if (Current.ToString().StartsWith(Prefix))
			{
				return true;
			}
		}
		return false;
	}
}

AShooterNPC::AShooterNPC()
{
	// names kept from AKochGuard: BP_KochGuard's saved component data still applies
	HealthComponent = CreateDefaultSubobject<UKochHealthComponent>(TEXT("Health"));
	HitReactionComponent = CreateDefaultSubobject<UKochHitReactionComponent>(TEXT("Hit Reaction"));
	StatusComponent = CreateDefaultSubobject<UKochStatusComponent>(TEXT("Status"));
	DyingComponent = CreateDefaultSubobject<UKochDyingComponent>(TEXT("Dying"));
	GoreComponent = CreateDefaultSubobject<UKochGoreComponent>(TEXT("Gore"));
	VoiceSetAsset = TSoftObjectPtr<UKochVoiceSet>(FSoftObjectPath(TEXT("/Game/KochSimulator/Combat/DA_KochVoice_Default.DA_KochVoice_Default")));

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
	DyingComponent->OnBledOut.AddUObject(this, &AShooterNPC::HandleBledOut);

	// one shared voice set; each man gets his own pitch so a squad does not sound like one throat
	VoiceSet = VoiceSetAsset.Get();
	if (!VoiceSet && !VoiceSetAsset.IsNull() && FPackageName::DoesPackageExist(VoiceSetAsset.ToSoftObjectPath().GetLongPackageName()))
	{
		VoiceSet = VoiceSetAsset.LoadSynchronous();
	}
	VoicePitch = VoiceSet ? FMath::FRandRange(VoiceSet->PitchRange.X, VoiceSet->PitchRange.Y) : 1.0f;
	DyingComponent->SetVoice(VoiceSet, VoicePitch);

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
	GetWorld()->GetTimerManager().ClearTimer(PickupTimer);
	GetWorld()->GetTimerManager().ClearTimer(GunClearTimer);
}

void AShooterNPC::ReleaseGunMesh(USkeletalMeshComponent& Gun, const FVector& Velocity)
{
	StopShooting();
	bGunDropped = true;
	GunCollisionProfile = Gun.GetCollisionProfileName();
	Gun.DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	Gun.SetCollisionProfileName(FName("PhysicsActor"));
	Gun.SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Gun.SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);
	Gun.SetSimulatePhysics(true);
	for (FBodyInstance* Body : Gun.Bodies)
	{
		if (Body && Body->IsValidBodyInstance())
		{
			Body->SetMaxDepenetrationVelocity(GunMaxDepenetration);
			Body->SetUseCCD(true); // thin and fast: it would fall through the floor
			Body->LinearDamping = 0.1f;
			Body->AngularDamping = 0.8f; // a rifle tumbles once or twice, not like a propeller
			Body->UpdateDampingProperties();
		}
	}
	Gun.SetAllPhysicsLinearVelocity(Velocity);
	// a dead hand opens: the gun turns over as it goes
	Gun.SetAllPhysicsAngularVelocityInDegrees(FMath::VRand() * FMath::FRandRange(150.0f, 300.0f));
	GetWorld()->GetTimerManager().SetTimer(GunClearTimer, this, &AShooterNPC::LetGunTouchBodies, GunClearTime, false);
}

void AShooterNPC::LetGunTouchBodies()
{
	USkeletalMeshComponent* Gun = Weapon ? Weapon->GetThirdPersonMesh() : nullptr;
	if (Gun && bGunDropped && Gun->IsSimulatingPhysics())
	{
		Gun->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
	}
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

bool AShooterNPC::IsDying() const
{
	return DyingComponent->IsDying();
}

bool AShooterNPC::IsSurrendered() const
{
	return bSurrendered;
}

AActor* AShooterNPC::GetDroppedWeapon() const
{
	return StatusComponent->GetDroppedWeapon();
}

void AShooterNPC::Speak(EKochVoiceCue Cue) const
{
	if (UKochVoiceSubsystem* Voices = GetWorld()->GetSubsystem<UKochVoiceSubsystem>())
	{
		Voices->Speak(const_cast<AShooterNPC*>(this), VoiceSet, Cue, VoicePitch);
	}
}

void AShooterNPC::SpeakDeath(const FKochDamageInfo& Info) const
{
	UKochVoiceSubsystem* Voices = GetWorld()->GetSubsystem<UKochVoiceSubsystem>();
	if (!Voices)
	{
		return;
	}
	if (Info.IsHeadshot())
	{
		// a bullet through the head stops the voice mid-breath; through the throat it gurgles
		if (NPCBoneUnder(GetMesh(), Info.BoneName, TEXT("neck")) && !NPCBoneUnder(GetMesh(), Info.BoneName, TEXT("head")))
		{
			Voices->Speak(const_cast<AShooterNPC*>(this), VoiceSet, EKochVoiceCue::Choke, VoicePitch);
		}
		else
		{
			Voices->Silence(this);
		}
		return;
	}
	// some die with a cry, some without a sound
	if (FMath::FRand() < 0.7f)
	{
		Voices->Speak(const_cast<AShooterNPC*>(this), VoiceSet, EKochVoiceCue::Death, VoicePitch);
	}
}

float AShooterNPC::TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	// shooter to hit point: close shots bleed and tear more
	auto MeasureDistance = [EventInstigator](FKochDamageInfo& Hit)
	{
		if (const APawn* Shooter = EventInstigator ? EventInstigator->GetPawn() : nullptr)
		{
			Hit.ShotDistance = static_cast<float>(FVector::Dist(Shooter->GetActorLocation(), Hit.HitLocation));
		}
	};

	if (bIsDead)
	{
		if (Damage <= 0.0f)
		{
			return 0.0f;
		}
		FKochDamageInfo Hit = HealthComponent->DescribeHit(Damage, DamageEvent, EventInstigator);
		MeasureDistance(Hit);
		const EKochGorePart Severed = GoreComponent->AddHit(Hit);
		const bool bFinished = DyingComponent->IsDying();
		if (bFinished)
		{
			FinishOff(Hit);
		}
		else
		{
			// a body still bleeds when shot; the bullet already pushed it (or, while it settles, the hit is queued with the death
			// push); a frozen corpse must show it
			HitReactionComponent->PlayWoundEffects(Hit);
			HitReactionComponent->AddRagdollHit(Hit);
			if (UKochCorpseSubsystem* Corpses = GetWorld()->GetSubsystem<UKochCorpseSubsystem>())
			{
				Corpses->WakeCorpse(this);
			}
		}
		GoreComponent->Sever(Severed, Hit);
		return bFinished ? Damage : 0.0f;
	}

	if (bBossBody && DamageEvent.DamageTypeClass && DamageEvent.DamageTypeClass->IsChildOf(UKochTakedownDamageType::StaticClass()))
	{
		Damage = FMath::Min(Damage, HealthComponent->GetMaxHealth() * 0.1f);
	}
	FKochDamageInfo Info;
	const float Applied = HealthComponent->HandleDamage(Damage, DamageEvent, EventInstigator, &Info);
	if (Applied <= 0.0f)
	{
		return 0.0f;
	}
	CurrentHP = HealthComponent->GetHealth();
	MeasureDistance(Info);
	HitReactionComponent->PlayWoundEffects(Info);

	// a part that comes off ends the fight whatever health is left: a lost arm or shin leaves him bleeding out on the floor,
	// a head, a thigh or an open belly kills at once
	const EKochGorePart Severed = bBossBody && !Info.bKilled ? EKochGorePart::None : GoreComponent->AddHit(Info);
	if (Info.bKilled || Severed != EKochGorePart::None)
	{
		Info.bKilled = true;
		KillingHit = Info;
		UKochKillFeedSubsystem::ReportDeath(this, EventInstigator, DamageCauser, Info.IsHeadshot());
		if (UKochKillFeelSubsystem* KillFeel = GetWorld()->GetSubsystem<UKochKillFeelSubsystem>())
		{
			KillFeel->OnKill(this, Info);
		}

		// some lethal hits leave him dying on the floor for a few seconds (capped world-wide)
		const UKochCorpseSubsystem* Corpses = GetWorld()->GetSubsystem<UKochCorpseSubsystem>();
		const bool bLimb = Severed != EKochGorePart::None && Severed != EKochGorePart::Head && Severed != EKochGorePart::Belly
			&& Severed != EKochGorePart::ThighL && Severed != EKochGorePart::ThighR;
		const bool bCanDie = Corpses && Corpses->CanStartDying();
		Die(bCanDie && (Severed == EKochGorePart::None ? DyingComponent->ShouldDieSlowly(Info) : bLimb));
	}
	else
	{
		ReactToHit(Info);
	}
	// after the death reaction: the body is a ragdoll by now
	GoreComponent->Sever(Severed, Info);

	return Applied;
}

void AShooterNPC::ReactToHit(const FKochDamageInfo& Info)
{
	if (bBossBody)
	{
		HitReactionComponent->PlayHitReaction(Info); // he feels it, he does not stop for it
		if (FMath::FRand() < 0.12f)
		{
			Speak(EKochVoiceCue::Pain);
		}
		return;
	}
	HitReactionComponent->PlayHitReaction(Info);
	StatusComponent->Stagger(HitReactionComponent->GetStaggerTime(Info));

	const bool bMelee = Info.DamageType && Info.DamageType->IsChildOf(UKochMeleeDamageType::StaticClass());
	const bool bHeavy = bMelee || Info.Zone == EKochHitZone::Leg || Info.Damage >= 40.0f;
	Speak(bHeavy ? EKochVoiceCue::PainHeavy : EKochVoiceCue::Pain);

	// a leg or arm shot, or a blade, leaves him reeling: open to a finisher (melee key) for a moment
	if (bMelee || Info.Zone == EKochHitZone::Leg || Info.Zone == EKochHitZone::Arm)
	{
		StatusComponent->SetFinishable(FinishableTime);
	}

	if (bSurrendered)
	{
		return;
	}

	// a round in the arm or the hand: the gun goes flying
	if (Info.Zone == EKochHitZone::Arm && Weapon && !bGunDropped)
	{
		const float Chance = NPCBoneUnder(GetMesh(), Info.BoneName, NPCForearmPrefix) ? WeaponDropChanceHand : WeaponDropChanceArm;
		if (FMath::FRand() < Chance)
		{
			DropWeapon(Info.ShotDirection, true);
			Speak(EKochVoiceCue::PainHeavy);
		}
	}

	// a shot through the knee or shin: some give up
	if (DyingComponent->ShouldSurrender(Info))
	{
		StartSurrender();
		return;
	}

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
	if (bKneeBuckled && !bIsDead && !bSurrendered && !bPickingUp)
	{
		UnCrouch();
	}
	bKneeBuckled = false;
}

void AShooterNPC::DropWeapon(const FVector& Push, bool bAutoPickUp, float Speed)
{
	USkeletalMeshComponent* Gun = Weapon ? Weapon->GetThirdPersonMesh() : nullptr;
	if (!Gun || bGunDropped)
	{
		return;
	}

	// out of the hand along the shot, tumbling a little
	ReleaseGunMesh(*Gun, (Push.GetSafeNormal2D() + FVector(0.0, 0.0, 0.4)).GetSafeNormal() * Speed);

	StatusComponent->SetDisarmed(Weapon);
	PickupTries = 0;
	if (bAutoPickUp)
	{
		GetWorld()->GetTimerManager().SetTimer(PickupTimer, this, &AShooterNPC::RetryPickUp, 1.3f, false);
	}
}

void AShooterNPC::RetryPickUp()
{
	// the AI may have walked him closer meanwhile: try a few times, then leave it to the AI
	if (!TryPickUpWeapon() && StatusComponent->IsDisarmed() && ++PickupTries < 4)
	{
		GetWorld()->GetTimerManager().SetTimer(PickupTimer, this, &AShooterNPC::RetryPickUp, 1.5f, false);
	}
}

bool AShooterNPC::TryPickUpWeapon()
{
	const USkeletalMeshComponent* Gun = Weapon ? Weapon->GetThirdPersonMesh() : nullptr;
	if (!Gun || bIsDead || bSurrendered || bPickingUp || !StatusComponent->IsDisarmed())
	{
		return false;
	}
	const FVector Delta = Gun->GetComponentLocation() - GetActorLocation();
	if (Delta.Size2D() > WeaponPickupReach || FMath::Abs(Delta.Z) > 150.0f)
	{
		return false;
	}

	// bends down for it
	bPickingUp = true;
	StopAIMovement();
	if (!bIsCrouched && CanCrouch())
	{
		Crouch();
	}
	GetWorld()->GetTimerManager().SetTimer(PickupTimer, this, &AShooterNPC::FinishPickUp, NPCPickupTime, false);
	return true;
}

void AShooterNPC::FinishPickUp()
{
	bPickingUp = false;
	USkeletalMeshComponent* Gun = Weapon ? Weapon->GetThirdPersonMesh() : nullptr;
	if (!Gun || bIsDead || bSurrendered)
	{
		return;
	}

	GetWorld()->GetTimerManager().ClearTimer(GunClearTimer);
	Gun->SetSimulatePhysics(false);
	Gun->SetCollisionProfileName(GunCollisionProfile);
	AttachWeaponMeshes(Weapon);
	bGunDropped = false;
	if (!bKneeBuckled)
	{
		UnCrouch();
	}
	StatusComponent->SetDisarmed(nullptr);
}

void AShooterNPC::StartSurrender()
{
	if (bSurrendered || bIsDead)
	{
		return;
	}

	// he drops to his knees, lets the gun fall and begs; the AI stops (agent AI can read IsSurrendered and take over)
	bSurrendered = true;
	GetWorld()->GetTimerManager().ClearTimer(KneeBuckleTimer);
	GetWorld()->GetTimerManager().ClearTimer(PickupTimer);
	bKneeBuckled = false;
	DropWeapon(GetActorForwardVector() * 0.3f, false);
	StopAILogic();
	StopAIMovement();
	if (!bIsCrouched && CanCrouch())
	{
		Crouch();
	}
	HitReactionComponent->PlaySurrenderPose();
	StatusComponent->SetSurrendered(true);
	DyingComponent->StartSurrenderPleas();
}

void AShooterNPC::FinishOff(const FKochDamageInfo& Info)
{
	// already down: any hit ends it, with that hit's blood and push
	HitReactionComponent->PlayWoundEffects(Info);
	DyingComponent->StopDying();
	if (UKochVoiceSubsystem* Voices = GetWorld()->GetSubsystem<UKochVoiceSubsystem>())
	{
		Voices->Silence(this);
	}
	KillingHit = Info;
	HitReactionComponent->StartDeath(Info);
	Tags.AddUnique(Koch::CorpseTag);
}

void AShooterNPC::HandleBledOut()
{
	Tags.AddUnique(Koch::CorpseTag);
}

void AShooterNPC::StopAILogic() const
{
	if (const AController* AI = GetController())
	{
		if (UBrainComponent* Brain = AI->FindComponentByClass<UBrainComponent>())
		{
			Brain->StopLogic(TEXT("Surrendered"));
		}
	}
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
	// no simulated chain while the knife pulls him into place
	HitReactionComponent->CancelFlinch();
	StopShooting();
	StopAIMovement();
	StatusComponent->Stagger(Duration);
	GetCharacterMovement()->StopMovementImmediately();
}

void AShooterNPC::SetBossBody()
{
	bBossBody = true;
	KneeBuckleTime = 0.0f;
	HealthComponent->SetHeadshotKills(false);
}

void AShooterNPC::SetVoicePitch(float Pitch)
{
	VoicePitch = Pitch;
	DyingComponent->SetVoice(VoiceSet, VoicePitch);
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

void AShooterNPC::Die(bool bSlowly)
{
	// ignore if already dead
	if (bIsDead)
	{
		return;
	}

	// raise the dead flag: out of the fight either way (a dying man is no longer an enemy)
	bIsDead = true;
	bSurrendered = false;

	// grant the death tags: the template's, and the corpse contract (the body stays; UKochCorpseSubsystem caps them).
	// A dying man gets the corpse tag when he has bled out (or is finished off); meanwhile UKochStatusComponent::DyingTag.
	Tags.AddUnique(DeathTag);
	if (!bSlowly)
	{
		Tags.AddUnique(Koch::CorpseTag);
	}

	StatusComponent->ClearAll();
	DyingComponent->StopSurrenderPleas();
	GetWorld()->GetTimerManager().ClearTimer(KneeBuckleTimer);
	GetWorld()->GetTimerManager().ClearTimer(PickupTimer);

	// call the delegate
	OnPawnDeath.Broadcast();

	// increment the team score
	if (AShooterGameMode* GM = Cast<AShooterGameMode>(GetWorld()->GetAuthGameMode()))
	{
		GM->IncrementTeamScore(TeamByte);
	}

	// disable capsule collision
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// the body falls on with his last step; then movement stops for good (a capsule without collision would fall out of the world)
	HitReactionComponent->SetCarriedVelocity(GetVelocity());
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->StopActiveMovement();
	GetCharacterMovement()->DisableMovement();
	GetCharacterMovement()->SetComponentTickEnabled(false);

	if (bSlowly)
	{
		// he goes down screaming and bleeds out on the floor
		// it falls from his hands as he goes down
		DropWeapon(KillingHit.ShotDirection, false, 60.0f);
		HitReactionComponent->StartDyingFall(KillingHit);
		const APawn* Killer = KillingHit.Instigator ? KillingHit.Instigator->GetPawn() : nullptr;
		DyingComponent->StartDying(KillingHit, Killer);
		Speak(EKochVoiceCue::PainHeavy);
		return;
	}

	SpeakDeath(KillingHit);
	StartDeathPhysics();
}

void AShooterNPC::StartDeathPhysics()
{
	if (USkeletalMeshComponent* Gun = Weapon && !bGunDropped ? Weapon->GetThirdPersonMesh() : nullptr)
	{
		// the gun leaves the dead hand with the shot, to one side and a little up, so it falls clear of the body
		const FVector Shot = KillingHit.ShotDirection.GetSafeNormal2D();
		const FVector Side = FVector::CrossProduct(Shot, FVector::UpVector) * (FMath::RandBool() ? 1.0 : -1.0);
		ReleaseGunMesh(*Gun, (Shot + Side * 0.6 + FVector(0.0, 0.0, 0.4)).GetSafeNormal() * 110.0f);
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
