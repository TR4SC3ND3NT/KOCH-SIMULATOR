// Copyright Epic Games, Inc. All Rights Reserved.


#include "ShooterCharacter.h"
#include "Player/KochTrueFirstPersonComponent.h"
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
#include "Weapons/KochGuitarCaseComponent.h"
#include "Weapons/KochInventoryComponent.h"
#include "Weapons/KochWeaponData.h"
#include "Player/KochHurtFeedbackComponent.h"
#include "Combat/KochQuickMeleeComponent.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Variant_Shooter/ShooterPlayerController.h"
#include "Combat/KochCombatTypes.h"

static TAutoConsoleVariable<int32> CVarKochGod(TEXT("koch.God"), 0, TEXT("1 = the player takes no damage (testing)."));

AShooterCharacter::AShooterCharacter()
{
	// create the noise emitter component
	PawnNoiseEmitter = CreateDefaultSubobject<UPawnNoiseEmitterComponent>(TEXT("Pawn Noise Emitter"));

	// weapon handling and stance (Source/KochSimulator/Player)
	RecoilComponent = CreateDefaultSubobject<UKochRecoilComponent>(TEXT("Recoil"));
	StanceComponent = CreateDefaultSubobject<UKochStanceComponent>(TEXT("Stance"));
	ViewMotionComponent = CreateDefaultSubobject<UKochViewMotionComponent>(TEXT("View Motion"));

	// arsenal and the guitar case the rifle travels in (Source/KochSimulator/Weapons)
	InventoryComponent = CreateDefaultSubobject<UKochInventoryComponent>(TEXT("Inventory"));
	GuitarCase = CreateDefaultSubobject<UKochGuitarCaseComponent>(TEXT("Guitar Case"));
	GuitarCase->SetupAttachment(GetMesh());
	CreateDefaultSubobject<UKochQuickMeleeComponent>(TEXT("Quick Melee")); // V: knife stab, takedown or finisher (Combat/)

	// first-person rendering: the gun in hand is drawn at a narrower FOV than the world (90) so it reads at a natural
	// size without the fish-eye stretch; 74 keeps it smaller on screen than the template's 70
	GetFirstPersonCameraComponent()->FirstPersonFieldOfView = 74.0f;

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

	// the hero sets out armed: rifle in the guitar case, plus the inventory's loadout, all put away
	InventoryComponent->GrantStartingLoadout(StarterWeaponClass);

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

		// slots 1-4, wheel, fire mode
		InventoryComponent->SetupInput(EnhancedInputComponent);
	}

}

float AShooterCharacter::TakeDamage(float Damage, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	// ignore if already dead, or shielded by a cutscene (SetCanBeDamaged: gas and direct damage bypass the bullets' check)
	if (CurrentHP <= 0.0f || !CanBeDamaged())
	{
		return 0.0f;
	}

	// testing aid: "koch.God 1" keeps the player at full health, e.g. to watch an enemy fight;
	// "koch.God 2" (autoplay videos) takes hits and their feedback but never drops below KochGodFloor of max health
	const int32 GodMode = IsPlayerControlled() ? CVarKochGod.GetValueOnGameThread() : 0;
	if (GodMode == 1)
	{
		return 0.0f;
	}

	// KOCH enemies scale their damage per difficulty (see FKochEnemyTuning::DamageScale)
	if (const AKochEnemyCharacter* Enemy = Cast<AKochEnemyCharacter>(DamageCauser ? DamageCauser->GetInstigator() : nullptr))
	{
		Damage *= Enemy->GetActiveTuning().DamageScale;
	}
	if (GodMode >= 2)
	{
		constexpr float KochGodFloor = 0.22f;
		constexpr double KochGodRegenDelay = 6.0;    // s without a hit before the bar refills
		constexpr float KochGodRegenPerSecond = 0.05f; // of max health
		static double LastGodHitTime = -1.0e9;       // one player: a static is enough for this testing aid
		const double Now = GetWorld()->GetTimeSeconds();
		const double Calm = Now - LastGodHitTime - KochGodRegenDelay;
		if (Calm > 0.0 && LastGodHitTime <= Now)
		{
			CurrentHP = FMath::Min(MaxHP, CurrentHP + MaxHP * KochGodRegenPerSecond * static_cast<float>(Calm));
		}
		LastGodHitTime = Now;
		Damage = FMath::Min(Damage, FMath::Max(0.0f, CurrentHP - MaxHP * KochGodFloor));
		if (Damage <= 0.0f)
		{
			return 0.0f;
		}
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
	// straight to the gun on the press frame (no buffering here; the weapon queues a press inside its cyclic interval)
	if (!IsDead())
	{
		InventoryComponent->StartUse();
	}
}

void AShooterCharacter::DoStopFiring()
{
	InventoryComponent->StopUse();
}

void AShooterCharacter::DoSwitchWeapon()
{
	if (!IsDead())
	{
		InventoryComponent->SelectAdjacent(1);
	}
}

void AShooterCharacter::DoToggleWeapon()
{
	if (!IsDead())
	{
		InventoryComponent->ToggleHolster();
	}
}

void AShooterCharacter::DoReload()
{
	if (!IsDead())
	{
		InventoryComponent->Reload();
	}
}

void AShooterCharacter::NotifyDamageDealt(const FKochDamageInfo& Info)
{
	// subtle, sound-first confirmation: a dull tick per hit, a sharper one for the head, a low thump for the kill
	const double Now = GetWorld()->GetTimeSeconds();
	USoundBase* Sound = Info.bKilled ? KillConfirmSound.Get()
		: (Info.Zone == EKochHitZone::Head && HeadshotConfirmSound ? HeadshotConfirmSound.Get() : HitConfirmSound.Get());
	if (Sound && (Info.bKilled || Now - LastHitConfirmTime > 0.06))
	{
		UGameplayStatics::PlaySound2D(this, Sound);
		LastHitConfirmTime = Now;
	}
	APlayerController* Player = Cast<APlayerController>(GetController());
	if (AShooterPlayerController* ShooterPlayer = Cast<AShooterPlayerController>(Player))
	{
		ShooterPlayer->ShowHitMarker(Info.bKilled);
	}
	if (Player && Player->PlayerCameraManager)
	{
		const float Punch = Info.bKilled ? KillPunchScale * (Info.IsHeadshot() || Info.GetGoreScale() >= 1.2f ? 1.5f : 1.0f)
			: (Now - LastHitPunchTime > 0.08 ? HitPunchScale : 0.0f);
		if (Punch > 0.0f)
		{
			Player->PlayerCameraManager->StartCameraShake(UKochCameraPunchShake::StaticClass(), Punch);
			LastHitPunchTime = Now;
		}
	}
}

bool AShooterCharacter::HasWeaponDrawn() const
{
	return InventoryComponent && InventoryComponent->HasAnythingInHand();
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

	// the world gun goes in the body's right hand: the first socket of the gun's grip list that the body has
	// (new suit body: weapon_r; mannequin: HandGrip_R), else the hand bone, plus the gun's grip offset
	USkeletalMeshComponent* Body = GetMesh();
	const UKochWeaponData* Data = Weapon->GetWeaponData();
	FName HandSocket = NAME_None;
	if (Data)
	{
		for (const FName& Candidate : Data->Grip.HandSockets)
		{
			if (Body->DoesSocketExist(Candidate))
			{
				HandSocket = Candidate;
				break;
			}
		}
	}
	if (HandSocket.IsNone())
	{
		HandSocket = Body->DoesSocketExist(ThirdPersonWeaponSocket) ? ThirdPersonWeaponSocket : FName("hand_r");
	}
	Weapon->GetThirdPersonMesh()->AttachToComponent(Body, AttachmentRule, HandSocket);
	if (Data)
	{
		Weapon->GetThirdPersonMesh()->SetRelativeTransform(Data->Grip.Offset);
	}

	// classic arms rig: its own first-person gun. True first person: the first-person gun rides on the world one (unused)
	if (GetFirstPersonBody())
	{
		Weapon->GetFirstPersonMesh()->AttachToComponent(Weapon->GetThirdPersonMesh(), FAttachmentTransformRules::SnapToTargetIncludingScale);
	}
	else
	{
		Weapon->GetFirstPersonMesh()->AttachToComponent(GetFirstPersonMesh(), AttachmentRule, FirstPersonWeaponSocket);
	}
}

USkeletalMeshComponent* AShooterCharacter::GetFirstPersonBody() const
{
	// true first person when asked for, or when the arms-only rig has no mesh any more
	const USkeletalMeshComponent* Arms = GetFirstPersonMesh();
	return (bTrueFirstPerson || !Arms || !Arms->GetSkeletalMeshAsset()) ? GetMesh() : nullptr;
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
	// per-weapon camera punch and weapon jolt come from the data of the gun in hand
	const AShooterWeapon* Weapon = InventoryComponent->GetHeldWeapon();
	const UKochWeaponData* Data = Weapon ? Weapon->GetWeaponData() : nullptr;
	RecoilComponent->AddKick(RecoilSpec, Data ? Data->CameraPunch : 1.0f);
	StanceComponent->NotifyFired();
	ViewMotionComponent->NotifyFired(Data ? Data->ViewKick : -1.0f);
	if (UKochTrueFirstPersonComponent* TrueFirstPerson = FindComponentByClass<UKochTrueFirstPersonComponent>())
	{
		TrueFirstPerson->NotifyFired(); // authored fire clip on the arms and the gun
	}
}

float AShooterCharacter::GetWeaponSpreadScale() const
{
	return StanceComponent->GetSpreadScale();
}

void AShooterCharacter::UpdateWeaponHUD(int32 CurrentAmmo, int32 MagazineSize)
{
	OnBulletCountUpdated.Broadcast(MagazineSize, CurrentAmmo);
}

void AShooterCharacter::UpdateReserveAmmo(const AShooterWeapon* Weapon, int32 Reserve, bool bLimited)
{
	// rounds picked up for a gun on the back do not change the counter of the one in hand
	if (Weapon && Weapon == InventoryComponent->GetHeldWeapon())
	{
		OnReserveAmmoUpdated.Broadcast(Reserve, bLimited);
	}
}

void AShooterCharacter::OnWeaponReloadStep(const AShooterWeapon* Weapon, EKochReloadStep Step)
{
	const UKochWeaponData* Data = Weapon ? Weapon->GetWeaponData() : nullptr;
	if (!Data || Weapon != InventoryComponent->GetHeldWeapon())
	{
		return;
	}
	const FKochHandlingMotion& Motion = Data->Handling;
	switch (Step)
	{
	case EKochReloadStep::Started:
		ViewMotionComponent->SetHandlingOffset(Motion.ReloadOffset, Motion.Frequency);
		break;
	case EKochReloadStep::RoundIn:
		ViewMotionComponent->AddHandlingJolt(Motion.RoundJolt);
		break;
	case EKochReloadStep::Ended:
		ViewMotionComponent->SetHandlingOffset(FVector::ZeroVector, Motion.Frequency);
		break;
	}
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
	// pickups: into its inventory slot and straight into the hands
	InventoryComponent->AddWeapon(WeaponClass, true);
}

void AShooterCharacter::OnWeaponActivated(AShooterWeapon* Weapon)
{
	// the inventory raised this gun: its poses, view motion and ammo counter (aiming waits for the draw to end)
	ViewMotionComponent->SetWeapon(Weapon);

	// update the bullet counter
	OnBulletCountUpdated.Broadcast(Weapon->GetMagazineSize(), Weapon->GetBulletCount());
	OnReserveAmmoUpdated.Broadcast(Weapon->GetReserveAmmo(), Weapon->HasLimitedReserve());

	// set the character mesh AnimInstances
	GetFirstPersonMesh()->SetAnimInstanceClass(Weapon->GetFirstPersonAnimInstanceClass());
	GetMesh()->SetAnimInstanceClass(Weapon->GetThirdPersonAnimInstanceClass());
}

void AShooterCharacter::OnWeaponDeactivated(AShooterWeapon* Weapon)
{
	// put away: back to the unarmed poses and an empty ammo counter until the next item comes up
	ViewMotionComponent->SetWeapon(nullptr);
	GetFirstPersonMesh()->SetAnimInstanceClass(UnarmedFirstPersonAnimClass);
	GetMesh()->SetAnimInstanceClass(UnarmedThirdPersonAnimClass);
	OnBulletCountUpdated.Broadcast(0, 0);
	OnReserveAmmoUpdated.Broadcast(0, false);
}

void AShooterCharacter::OnSemiWeaponRefire()
{
	// unused
}

void AShooterCharacter::Die()
{
	// drop whatever is in hand at once
	InventoryComponent->HandleOwnerDeath();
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
