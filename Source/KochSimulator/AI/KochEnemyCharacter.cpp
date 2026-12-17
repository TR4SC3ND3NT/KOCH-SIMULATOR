// See KochEnemyCharacter.h.

#include "KochEnemyCharacter.h"
#include "KochDifficultySubsystem.h"
#include "KochSquadSubsystem.h"
#include "KochAwarenessComponent.h"
#include "KochZombieComponent.h"
#include "KochKillFeedSubsystem.h"
#include "Combat/KochHealthComponent.h"
#include "AIController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "ShooterWeapon.h"
#include "Engine/World.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/BlendSpace.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "GameplayTagAssetInterface.h"
#include "NativeGameplayTags.h"

// Shared with the pepper spray (R3 kills agent): either this gameplay tag (owner implements IGameplayTagAssetInterface)
// or the plain actor tag of the same name marks a blinded character.
UE_DEFINE_GAMEPLAY_TAG_COMMENT(KochEnemyTag_StateBlinded, "Koch.State.Blinded", "Character cannot see (pepper spray): no sight, no shooting.");

const FName AKochEnemyCharacter::BlindedTag(TEXT("Koch.State.Blinded"));

namespace
{
	constexpr float FootstepTickInterval = 0.05f; // s; at most 50 ms late at ~3 steps/s
	constexpr float BodyShotHeadClearance = 35.0f; // cm below the head bone, beyond the weapon's headshot radius

	/** Global fairness on top of each Blueprint's DamageScale (playtest 2026-12-09: a death every 12 s on Medium). */
	float KochEnemyDamageFairness(EKochDifficulty Difficulty)
	{
		switch (Difficulty)
		{
		case EKochDifficulty::Easy:   return 0.5f;
		case EKochDifficulty::Medium: return 0.65f;
		default:                      return 1.0f;
		}
	}
	constexpr float KochEnemyWalkStrideScale = 0.55f;       // a walking stride is ~0.8 m against a 1.5 m jog stride
}

AKochEnemyCharacter::AKochEnemyCharacter()
{
	Awareness = CreateDefaultSubobject<UKochAwarenessComponent>(TEXT("Awareness"));

	// MetaHuman parts on the third-person body; empty by default (plain Manny enemies leave them unset).
	FaceMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("FaceMesh"));
	FaceMesh->SetupAttachment(GetMesh());
	FaceMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	OutfitMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("OutfitMesh"));
	OutfitMesh->SetupAttachment(GetMesh());
	OutfitMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// Generic defaults from docs/design/enemies.md §3a/§5 (Medium = struct defaults for awareness); BP children override per type.
	FKochEnemyTuning Easy;
	Easy.ReactionTime = 0.6f;
	Easy.AimConeStill = 6.0f;
	Easy.AimConeRunning = 15.0f;
	Easy.RunSpeed = 340.0f;
	Easy.MaxHealth = 80.0f;
	Easy.SightRange = 2500.0f;
	Easy.SightHalfAngle = 55.0f;
	Easy.NoticeTime = 0.9f;
	Easy.HearingRange = 2000.0f;
	Easy.MemoryTime = 5.0f;
	Easy.SearchTime = 6.0f;

	FKochEnemyTuning Medium;
	Medium.ReactionTime = 0.35f;
	Medium.AimConeStill = 3.5f;
	Medium.AimConeRunning = 12.0f;
	Medium.RunSpeed = 400.0f;
	Medium.MaxHealth = 100.0f;

	FKochEnemyTuning Hard;
	Hard.ReactionTime = 0.2f;
	Hard.AimConeStill = 2.0f;
	Hard.AimConeRunning = 10.0f;
	Hard.RunSpeed = 440.0f;
	Hard.MaxHealth = 125.0f;
	Hard.SightRange = 4500.0f;
	Hard.SightHalfAngle = 80.0f;
	Hard.NoticeTime = 0.25f;
	Hard.HearingRange = 4000.0f;
	Hard.MemoryTime = 12.0f;
	Hard.SearchTime = 20.0f;

	Tuning.Add(EKochDifficulty::Easy, Easy);
	Tuning.Add(EKochDifficulty::Medium, Medium);
	Tuning.Add(EKochDifficulty::Hard, Hard);

	HeadAimChance.Add(EKochDifficulty::Easy, 0.0f);
	HeadAimChance.Add(EKochDifficulty::Medium, 0.2f);
	HeadAimChance.Add(EKochDifficulty::Hard, 1.0f);
}

void AKochEnemyCharacter::BeginPlay()
{
	if (!FMath::IsNearlyEqual(BodyScale, 1.0f))
	{
		SetActorScale3D(FVector(BodyScale));
	}
	AnchorLocation = GetActorLocation();

	// Face, outfit and any clothing piece the BP attaches to the body (top, pants, shoes) copy the body's
	// animated pose: no own anim instance, cheap for NPCs. Parts with their own anim class are left alone.
	TInlineComponentArray<USkeletalMeshComponent*> Parts(this);
	for (USkeletalMeshComponent* Part : Parts)
	{
		if (Part != GetMesh() && Part->GetAttachParent() == GetMesh() && Part->GetSkeletalMeshAsset() && !Part->GetAnimClass())
		{
			Part->SetLeaderPoseComponent(GetMesh());
		}
	}

	Super::BeginPlay();

	if (!bTuningApplied)
	{
		ApplyTuning(UKochDifficultySubsystem::GetCurrent(this));
	}
	if (UKochDifficultySubsystem* DifficultySubsystem = UKochDifficultySubsystem::Get(this))
	{
		DifficultySubsystem->OnDifficultyChanged.AddUniqueDynamic(this, &AKochEnemyCharacter::HandleDifficultyChanged);
	}
	if (UKochSquadSubsystem* Squad = GetWorld()->GetSubsystem<UKochSquadSubsystem>())
	{
		Squad->RegisterEnemy(this);
	}
	if (!FootstepSounds.IsEmpty())
	{
		GetWorldTimerManager().SetTimer(FootstepTimer, this, &AKochEnemyCharacter::UpdateFootsteps, FootstepTickInterval, true);
	}
	Awareness->OnStateChanged.AddUObject(this, &AKochEnemyCharacter::HandleAwarenessStateChanged);
	UKochZombieComponent::Infect(*this);
}

void AKochEnemyCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UKochDifficultySubsystem* DifficultySubsystem = UKochDifficultySubsystem::Get(this))
	{
		DifficultySubsystem->OnDifficultyChanged.RemoveDynamic(this, &AKochEnemyCharacter::HandleDifficultyChanged);
	}
	if (UWorld* World = GetWorld())
	{
		if (UKochSquadSubsystem* Squad = World->GetSubsystem<UKochSquadSubsystem>())
		{
			Squad->UnregisterEnemy(this);
		}
	}
	GetWorldTimerManager().ClearTimer(FootstepTimer);
	GetWorldTimerManager().ClearTimer(StaffAnimTimer);
	GetWorldTimerManager().ClearTimer(BlindTimer);
	Awareness->OnStateChanged.RemoveAll(this);
	Super::EndPlay(EndPlayReason);
}

void AKochEnemyCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	if (!bTuningApplied)
	{
		ApplyTuning(UKochDifficultySubsystem::GetCurrent(this)); // possession can precede BeginPlay
	}
	Awareness->BindToController(Cast<AAIController>(NewController));
}

void AKochEnemyCharacter::UnPossessed()
{
	Awareness->Unbind();
	Super::UnPossessed();
}

void AKochEnemyCharacter::HandleDifficultyChanged(EKochDifficulty NewDifficulty)
{
	ApplyTuning(NewDifficulty);
	Awareness->ApplyPerceptionTuning();
}

void AKochEnemyCharacter::ApplyTuning(EKochDifficulty Difficulty)
{
	const FKochEnemyTuning* Found = Tuning.Find(Difficulty);
	ActiveTuning = Found ? *Found : FKochEnemyTuning();
	ActiveTuning.DamageScale *= KochEnemyDamageFairness(Difficulty);

	// Full HP on the first apply (spawn); keep the HP fraction when difficulty changes mid-fight. Ignored once dead.
	SetMaxHealth(ActiveTuning.MaxHealth, bTuningApplied);
	bTuningApplied = true;

	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->MaxWalkSpeedCrouched = ActiveTuning.CrouchSpeed;
		Move->MaxAcceleration = ActiveTuning.MaxAcceleration;
		Move->BrakingDecelerationWalking = ActiveTuning.BrakingDeceleration;
		// Braking driven only by BrakingDecelerationWalking, so stop times are predictable (CS counter-strafe).
		Move->bUseSeparateBrakingFriction = true;
		Move->BrakingFriction = 0.0f;
		Move->GetNavAgentPropertiesRef().bCanCrouch = true;
	}
	ApplyMoveSpeed();
}

void AKochEnemyCharacter::MakeBoss(const FText& Name, float HealthScale)
{
	DisplayName = Name;
	SetBossBody();
	GetAwareness()->SetRelentless(true);
	if (UKochZombieComponent* Infection = IsMarksman() ? FindComponentByClass<UKochZombieComponent>() : nullptr)
	{
		Infection->DressAsBoss();
	}
	ScaleHealth(HealthScale);
}

void AKochEnemyCharacter::ScaleHealth(float Scale)
{
	const EKochDifficulty Difficulty = UKochDifficultySubsystem::GetCurrent(this);
	Tuning.FindOrAdd(Difficulty); // a type without an entry plays on the struct defaults
	for (TPair<EKochDifficulty, FKochEnemyTuning>& Entry : Tuning)
	{
		Entry.Value.MaxHealth *= Scale;
	}
	ApplyTuning(Difficulty);
}

float AKochEnemyCharacter::GetHealthShare() const
{
	const UKochHealthComponent* Health = GetHealthComponent();
	return Health->GetHealth() / FMath::Max(1.0f, Health->GetMaxHealth());
}

void AKochEnemyCharacter::SetStaffMode(UBlendSpace* Locomotion, float WalkSpeed)
{
	if (Weapon)
	{
		Weapon->Destroy();
		Weapon = nullptr;
	}
	for (TPair<EKochDifficulty, FKochEnemyTuning>& Entry : Tuning)
	{
		Entry.Value.RunSpeed = WalkSpeed;
	}
	ApplyTuning(UKochDifficultySubsystem::GetCurrent(this));

	USkeletalMeshComponent* Body = GetMesh();
	if (!Locomotion || !Body)
	{
		return;
	}
	StaffLocomotion = Locomotion;
	Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Body->PlayAnimation(Locomotion, /*bLooping*/ true);
	GetWorldTimerManager().SetTimer(StaffAnimTimer, this, &AKochEnemyCharacter::UpdateStaffAnimation, 0.05f, true);
}

void AKochEnemyCharacter::UpdateStaffAnimation()
{
	// BS_Idle_Walk_Run is 2D: X = direction (deg), Y = speed (cm/s), walk clips sit at 300. The staff always faces
	// where he walks, so direction is 0; below 300 cm/s the full walk clip plays slower instead of blending to idle (that slid).
	constexpr float WalkClipSpeed = 300.0f;
	if (UAnimSingleNodeInstance* Node = GetMesh() ? GetMesh()->GetSingleNodeInstance() : nullptr)
	{
		const float Speed = GetVelocity().Size2D();
		const bool bMoving = Speed > 10.0f;
		Node->SetBlendSpacePosition(FVector(0.0, bMoving ? WalkClipSpeed : 0.0f, 0.0));
		Node->SetPlayRate(bMoving ? FMath::Clamp(Speed / WalkClipSpeed, 0.4f, 1.0f) : 1.0f);
	}
}

void AKochEnemyCharacter::SetElroy(bool bNewElroy)
{
	if (bElroy != bNewElroy)
	{
		bElroy = bNewElroy;
		ApplyMoveSpeed();
	}
}

void AKochEnemyCharacter::SetMoveSpeedScale(float Scale)
{
	MoveSpeedScale = FMath::Clamp(Scale, 0.1f, 1.0f);
	ApplyMoveSpeed();
}

void AKochEnemyCharacter::ApplyMoveSpeed()
{
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		float Speed = ActiveTuning.RunSpeed * MoveSpeedScale * (bElroy ? 1.0f + ElroySpeedBonus : 1.0f);
		if (CalmWalkSpeed > 0.0f && Awareness->GetState() == EKochAwareness::Unaware)
		{
			Speed = FMath::Min(Speed, CalmWalkSpeed);
		}
		Move->MaxWalkSpeed = Speed;
	}
}

void AKochEnemyCharacter::SetCalmWalkSpeed(float Speed)
{
	CalmWalkSpeed = FMath::Max(0.0f, Speed);
	ApplyMoveSpeed();
}

void AKochEnemyCharacter::HandleAwarenessStateChanged(UKochAwarenessComponent* Source, EKochAwareness OldState, EKochAwareness NewState)
{
	if (NewState == EKochAwareness::Engage && OldState != EKochAwareness::Hunt)
	{
		// A fresh engagement (not a re-acquire mid-fight): warning shots and settling aim again.
		ShotsThisEngagement = 0;
		EngageStartTime = GetWorld()->GetTimeSeconds();
	}
	ApplyMoveSpeed(); // leaving Unaware lifts the calm walk cap at once
}

bool AKochEnemyCharacter::IsBlinded() const
{
	// pepper spray sets the status component (AShooterNPC); the tags are for tools without their own state
	if (Super::IsBlinded() || Tags.Contains(BlindedTag))
	{
		return true;
	}
	const IGameplayTagAssetInterface* TagOwner = Cast<IGameplayTagAssetInterface>(this);
	return TagOwner && TagOwner->HasMatchingGameplayTag(KochEnemyTag_StateBlinded);
}

void AKochEnemyCharacter::SetBlinded(float Seconds)
{
	Tags.AddUnique(BlindedTag);
	if (Seconds > 0.0f)
	{
		GetWorldTimerManager().SetTimer(BlindTimer, this, &AKochEnemyCharacter::ClearBlinded, Seconds, false);
	}
}

void AKochEnemyCharacter::ClearBlinded()
{
	Tags.Remove(BlindedTag);
	GetWorldTimerManager().ClearTimer(BlindTimer);
}

void AKochEnemyCharacter::DropWeapon()
{
	USkeletalMeshComponent* GunMesh = Weapon ? Weapon->GetThirdPersonMesh() : nullptr;
	if (!GunMesh)
	{
		return;
	}
	if (bIsShooting)
	{
		StopShooting();
	}
	// The weapon actor stays (StartShooting expects one); only its visible mesh leaves the hand.
	if (GunMesh->GetPhysicsAsset())
	{
		ReleaseGunMesh(*GunMesh, FVector::ZeroVector);
	}
	else
	{
		GunMesh->SetVisibility(false, true);
	}
}

void AKochEnemyCharacter::ApplyCrowdOptimizations()
{
	// URO skips anim updates by screen size (far = fewer updates); off screen only montages tick (hit reacts, reload).
	// Leader-pose parts (face, outfit) copy the body pose, so the body is the only one that needs it.
	if (USkeletalMeshComponent* Body = GetMesh())
	{
		Body->bEnableUpdateRateOptimizations = true;
		Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickMontagesWhenNotRendered;
	}
}

float AKochEnemyCharacter::GetEngagementConeScale() const
{
	const float OnTarget = static_cast<float>(GetWorld()->GetTimeSeconds() - EngageStartTime);
	const float Settle = FMath::Lerp(FirstAimConeScale, 1.0f, FMath::Clamp(OnTarget / AimSettleTime, 0.0f, 1.0f));
	const float TargetSpeed = CurrentAimTarget ? CurrentAimTarget->GetVelocity().Size2D() : 0.0f;
	return Settle + TargetSpeed * 0.01f * TargetSpeedCone / FMath::Max(ActiveTuning.AimConeStill, 0.5f);
}

FVector AKochEnemyCharacter::GetWeaponTargetLocation()
{
	if (CurrentAimTarget && ShotsThisEngagement++ < WarningShots)
	{
		// Warning shot: past his head or into the ground next to him, never into him.
		const FVector Eye = GetPawnViewLocation();
		const FVector TargetLocation = CurrentAimTarget->GetActorLocation();
		const FVector Side = FVector::CrossProduct((TargetLocation - Eye).GetSafeNormal(), FVector::UpVector).GetSafeNormal();
		return TargetLocation + Side * (FMath::RandBool() ? 1.0f : -1.0f) * FMath::FRandRange(90.0f, 150.0f)
			+ FVector(0.0, 0.0, FMath::FRandRange(-60.0f, 70.0f));
	}

	const float Speed2D = GetVelocity().Size2D();
	const float SpeedRatio = Speed2D / FMath::Max(ActiveTuning.RunSpeed, 1.0f);

	float Cone = ActiveTuning.AimConeStill;
	if (SpeedRatio > ActiveTuning.AccurateSpeedRatio)
	{
		Cone = FMath::GetMappedRangeValueClamped(
			FVector2f(ActiveTuning.AccurateSpeedRatio, 1.0f),
			FVector2f(ActiveTuning.AimConeStill, ActiveTuning.AimConeRunning),
			SpeedRatio);
	}
	if (bIsCrouched)
	{
		Cone *= ActiveTuning.CrouchConeScale;
	}
	Cone = FMath::Min(Cone * GetEngagementConeScale(), 30.0f);

	const ACharacter* TargetCharacter = Cast<ACharacter>(CurrentAimTarget);
	const USkeletalMeshComponent* TargetMesh = TargetCharacter ? TargetCharacter->GetMesh() : nullptr;
	if (bAimAtHead && TargetMesh && TargetMesh->DoesSocketExist(UKochKillFeedSubsystem::HeadshotBone))
	{
		// Read at the moment of the shot, so a moving target is aimed at where it is now.
		const FVector Eye = GetPawnViewLocation();
		const FVector Head = TargetMesh->GetSocketLocation(UKochKillFeedSubsystem::HeadshotBone);
		const float* Chance = HeadAimChance.Find(UKochDifficultySubsystem::GetCurrent(this));
		const bool bGoForHead = Chance && FMath::FRand() < *Chance;

		const FVector ToAim = (bGoForHead ? Head : TargetCharacter->GetActorLocation()) - Eye;
		const float ShotCone = bGoForHead ? Cone * HeadAimConeScale : Cone;
		const FVector AimDir = FMath::VRandCone(ToAim.GetSafeNormal(), FMath::DegreesToRadians(ShotCone));
		FVector AimPoint = Eye + AimDir * ToAim.Size();
		if (!bGoForHead)
		{
			AimPoint.Z = FMath::Min(AimPoint.Z, Head.Z - BodyShotHeadClearance); // a body shot stays below the head
		}
		return AimPoint;
	}

	AimVarianceHalfAngle = Cone; // consumed by AShooterNPC's cone sampling
	return Super::GetWeaponTargetLocation();
}

void AKochEnemyCharacter::AttachWeaponMeshes(AShooterWeapon* WeaponToAttach)
{
	Super::AttachWeaponMeshes(WeaponToAttach);

	USkeletalMeshComponent* Body = GetMesh();
	USkeletalMeshComponent* WeaponMesh = WeaponToAttach ? WeaponToAttach->GetThirdPersonMesh() : nullptr;
	if (!Body || !WeaponMesh)
	{
		return;
	}
	if (!Body->DoesSocketExist(ThirdPersonWeaponSocket) && Body->DoesSocketExist(WeaponFallbackBone))
	{
		WeaponMesh->AttachToComponent(Body, FAttachmentTransformRules(EAttachmentRule::SnapToTarget, false), WeaponFallbackBone);
		WeaponMesh->SetRelativeTransform(WeaponFallbackOffset);
	}
	// A small enemy still carries a full-size rifle.
	WeaponMesh->SetWorldScale3D(FVector::OneVector);

	// Nobody sees an NPC's first-person rifle, but projectiles spawn at its muzzle: keep it on the visible one.
	if (USkeletalMeshComponent* FirstPersonWeapon = WeaponToAttach->GetFirstPersonMesh())
	{
		FirstPersonWeapon->AttachToComponent(WeaponMesh, FAttachmentTransformRules::SnapToTargetIncludingScale);
		FirstPersonWeapon->SetVisibility(false);
	}
}

void AKochEnemyCharacter::PlayFiringMontage(UAnimMontage* Montage)
{
	// The weapon passes its own first-person montages; the body plays this enemy's third-person ones instead.
	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (!AnimInstance || bIsDead)
	{
		return;
	}
	UAnimMontage* BodyMontage = (Weapon && Weapon->IsReloading()) ? ReloadMontage.Get() : FireMontage.Get();
	if (BodyMontage)
	{
		AnimInstance->Montage_Play(BodyMontage);
	}
}

float AKochEnemyCharacter::TakeDamage(float Damage, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	// zones, reactions, death and the kill feed live in AShooterNPC; encounters only need to hear about the hit
	const float Applied = Super::TakeDamage(Damage, DamageEvent, EventInstigator, DamageCauser);
	if (Applied > 0.0f)
	{
		OnEnemyDamaged.Broadcast(this, Applied, EventInstigator, DamageCauser);
	}
	return Applied;
}

void AKochEnemyCharacter::UpdateFootsteps()
{
	const UCharacterMovementComponent* Move = GetCharacterMovement();
	const float Speed = GetVelocity().Size2D();
	const bool bRunning = Speed >= FootstepSpeedRatio * ActiveTuning.RunSpeed;
	const bool bAudibleWalk = !bRunning && WalkFootstepVolume > 0.0f && Speed >= MinFootstepSpeed;
	if (bIsDead || bIsCrouched || !Move || !Move->IsMovingOnGround() || (!bRunning && !bAudibleWalk))
	{
		FootstepDistance = 0.0f;
		return;
	}

	FootstepDistance += Speed * FootstepTickInterval;
	const float Stride = FootstepStride * BodyScale * (bRunning ? 1.0f : KochEnemyWalkStrideScale);
	if (FootstepDistance < Stride)
	{
		return;
	}
	FootstepDistance = FMath::Fmod(FootstepDistance, Stride);
	if (USoundBase* Sound = FootstepSounds[FMath::RandHelper(FootstepSounds.Num())])
	{
		const FVector Feet = GetActorLocation() - FVector(0.0f, 0.0f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Feet, bRunning ? 1.0f : WalkFootstepVolume);
	}
}
