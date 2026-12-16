// See KochBoss.h.

#include "AI/KochBoss.h"
#include "AI/KochAwarenessComponent.h"
#include "AI/KochK9.h"
#include "AI/KochNavigation.h"
#include "Combat/KochCombatTypes.h"
#include "Combat/KochDamageTypes.h"
#include "Combat/KochImpactEffects.h"
#include "Combat/KochStatusComponent.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "ShooterWeapon.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Navigation/PathFollowingComponent.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/Scene.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NavigationSystem.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"
#include "KochSimulator.h"

namespace
{
	constexpr double KochBossMoveInterval = 0.5;    // s between reposition move orders
	constexpr float KochBossTurnRate = 300.0f;      // deg/s facing the player (the shield must stay on him)
	constexpr float KochBossVisorIdle = 2.0f;       // cd; a dim glow so the lamp reads as part of the helmet
	constexpr float KochBossVisorFlare = 120.0f;    // cd during the telegraph
	const FName KochBossMuzzleSocket(TEXT("Muzzle"));
}

AKochBoss::AKochBoss()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false; // only while fighting

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Slab(TEXT("/Engine/BasicShapes/Cube.Cube"));
	ShieldMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShieldMesh"));
	ShieldMesh->SetupAttachment(GetCapsuleComponent());
	ShieldMesh->SetStaticMesh(Slab.Object);
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Steel(TEXT("/Game/KochSimulator/Greybox/Materials/MI_Steel_Paint_Dark.MI_Steel_Paint_Dark"));
	if (Steel.Succeeded())
	{
		ShieldMesh->SetMaterial(0, Steel.Object); // painted steel (the cube's own material is a grid)
	}
	ShieldMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	ShieldMesh->SetCollisionObjectType(ECC_WorldDynamic);
	ShieldMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	ShieldMesh->SetCollisionResponseToChannel(Koch::BulletChannel, ECR_Block); // bullets stop on the shield
	ShieldMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	ShieldMesh->SetCanEverAffectNavigation(false);

	// 6 x 70 x 110 cm slab held in front of his left side; lowered and swung out during the telegraph.
	ShieldUpTransform = FTransform(FRotator::ZeroRotator, FVector(55.0, -18.0, 5.0), FVector(0.06, 0.7, 1.1));
	ShieldDownTransform = FTransform(FRotator(0.0, -70.0, 25.0), FVector(20.0, -55.0, -35.0), FVector(0.06, 0.7, 1.1));
	ShieldMesh->SetRelativeTransform(ShieldUpTransform);

	VisorLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("VisorLight"));
	VisorLight->SetupAttachment(GetCapsuleComponent());
	VisorLight->SetRelativeLocation(FVector(25.0, 0.0, 75.0)); // in front of the helmet (capsule centre ~ hips)
	VisorLight->SetIntensityUnits(ELightUnits::Candelas);
	VisorLight->SetIntensity(KochBossVisorIdle);
	VisorLight->SetAttenuationRadius(250.0f);
	VisorLight->SetCastShadows(false);

	BossName = NSLOCTEXT("KochBoss", "Name", "Security Chief Dorn");
	K9HealthThresholds = { 0.66f, 0.33f };
	AIControllerClass = AAIController::StaticClass(); // own fight loop; the BP may keep the shooter controller (its StateTree is stopped)
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
}

void AKochBoss::BeginPlay()
{
	Super::BeginPlay();
	SetBossBody(); // or one bullet to the head in his opening ends the fight
	VisorLight->SetLightColor(TelegraphColor);
	GetAwareness()->SetPassive(true); // the fight loop below decides everything
}

void AKochBoss::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (BossState != EKochBossState::Dormant && BossState != EKochBossState::Dead)
	{
		if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
		{
			Narrative->HideBossHealth();
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AKochBoss::StartFight(APawn* InTarget)
{
	FightTarget = InTarget;
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		// Shield on the player while he moves: face the controller's focus, not the walking direction.
		Move->bOrientRotationToMovement = false;
		Move->bUseControllerDesiredRotation = true;
	}
	if (AAIController* Brain = Cast<AAIController>(GetController()))
	{
		Brain->SetFocus(InTarget);
	}
	KochNavigation::AddInvoker(*this, 2500.0f);
	SetActorTickEnabled(true);
	UpdateHealthBar();
	BeginReposition();
	UE_LOG(LogKochSimulator, Display, TEXT("Boss: fight started."));
}

void AKochBoss::StopStateTree()
{
	// The shooter controller of the Blueprint runs the enemy StateTree; the boss fights on his own.
	if (const AController* Brain = GetController())
	{
		if (UStateTreeAIComponent* Tree = Brain->FindComponentByClass<UStateTreeAIComponent>())
		{
			Tree->StopLogic(TEXT("Boss"));
		}
	}
	bStateTreeStopped = true;
}

////////////////////////////////////////////////////////////////////
// Fight loop

void AKochBoss::SetBossState(EKochBossState NewState, float Duration)
{
	BossState = NewState;
	StateUntil = GetWorld()->GetTimeSeconds() + Duration;
}

void AKochBoss::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bStateTreeStopped)
	{
		StopStateTree();
	}
	APawn* Target = FightTarget.Get();
	if (BossState == EKochBossState::Dead || BossState == EKochBossState::Dormant || !Target || !IsAlive())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();

	// Keep the shield (and the carbine) on him; frozen while staggered.
	if (BossState != EKochBossState::Stagger)
	{
		const float TargetYaw = (Target->GetActorLocation() - GetActorLocation()).Rotation().Yaw;
		SetActorRotation(FRotator(0.0, FMath::FixedTurn(GetActorRotation().Yaw, TargetYaw, KochBossTurnRate * DeltaSeconds), 0.0));
	}

	switch (BossState)
	{
	case EKochBossState::Reposition:
		UpdateReposition(DeltaSeconds);
		if (Now >= StateUntil && HasLineOfSight())
		{
			BeginTelegraph();
		}
		break;

	case EKochBossState::Telegraph:
		// Flicker so the flare reads at a glance, then attack.
		VisorLight->SetIntensity(KochBossVisorFlare * (0.75f + 0.25f * FMath::Sin(static_cast<float>(Now) * 40.0f)));
		if (Now >= StateUntil)
		{
			BeginAttack();
		}
		break;

	case EKochBossState::Attack:
		UpdateAttack();
		break;

	case EKochBossState::Recover:
	case EKochBossState::Stagger:
		if (Now >= StateUntil)
		{
			BeginReposition();
		}
		break;

	default:
		break;
	}
}

void AKochBoss::BeginReposition()
{
	SetShieldUp(true);
	VisorLight->SetIntensity(KochBossVisorIdle);
	bDashed = false;
	NextMoveTime = 0.0;
	SetBossState(EKochBossState::Reposition, FMath::FRandRange(RepositionTimeMin, RepositionTimeMax) * Tempo());
}

void AKochBoss::UpdateReposition(float DeltaSeconds)
{
	const APawn* Target = FightTarget.Get();
	AAIController* Brain = Cast<AAIController>(GetController());
	const double Now = GetWorld()->GetTimeSeconds();
	if (!Target || !Brain || Now < NextMoveTime)
	{
		return;
	}
	NextMoveTime = Now + KochBossMoveInterval;

	const FVector Self = GetActorLocation();
	const FVector ToTarget = (Target->GetActorLocation() - Self).GetSafeNormal2D();
	const FVector Side = FVector::CrossProduct(ToTarget, FVector::UpVector) * (FMath::RandBool() ? 1.0f : -1.0f);
	const float Distance = FVector::Dist2D(Self, Target->GetActorLocation());

	// Too close: back off (often a backstep dash). Too far: close in. In range: circle.
	FVector Direction = Side;
	if (Distance < PreferredRangeMin)
	{
		Direction = (-ToTarget + Side * 0.4f).GetSafeNormal();
	}
	else if (Distance > PreferredRangeMax || !HasLineOfSight())
	{
		Direction = (ToTarget + Side * 0.3f).GetSafeNormal();
	}

	if (!bDashed && FMath::FRand() < (bEnraged ? EnragedDashChance : DashChance) && GetCharacterMovement()->IsMovingOnGround())
	{
		bDashed = true;
		LaunchCharacter(Direction * DashSpeed + FVector(0.0, 0.0, 120.0), true, true);
		return;
	}

	FVector Goal = Self + Direction * 500.0f;
	FNavLocation NavGoal;
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (Nav && Nav->ProjectPointToNavigation(Goal, NavGoal, FVector(200.0, 200.0, 300.0)))
	{
		Goal = NavGoal.Location;
	}
	if (Brain->MoveToLocation(Goal, 50.0f, false, true, true, true) == EPathFollowingRequestResult::Failed)
	{
		Brain->MoveToLocation(Goal, 50.0f, false, false, false, true);
	}
}

void AKochBoss::BeginTelegraph()
{
	if (AAIController* Brain = Cast<AAIController>(GetController()))
	{
		Brain->StopMovement();
	}
	SetShieldUp(false); // the opening
	PlayBossSound(TelegraphSound, VisorLight->GetComponentLocation());
	const APawn* Target = FightTarget.Get();
	bShotgunAttack = Target && FVector::Dist2D(GetActorLocation(), Target->GetActorLocation()) < ShotgunRange;
	SetBossState(EKochBossState::Telegraph, TelegraphTime * Tempo());
}

void AKochBoss::BeginAttack()
{
	VisorLight->SetIntensity(KochBossVisorIdle);
	ShotsLeft = bShotgunAttack ? 1 : CarbineShots + (bEnraged ? EnragedExtraCarbineShots : 0);
	NextShotTime = 0.0;
	SetBossState(EKochBossState::Attack, 2.0f);
}

void AKochBoss::UpdateAttack()
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (ShotsLeft > 0 && Now >= NextShotTime)
	{
		--ShotsLeft;
		NextShotTime = Now + CarbineInterval;
		if (bShotgunAttack)
		{
			PlayBossSound(ShotgunSound, GetMuzzleLocation());
			for (int32 i = 0; i < ShotgunPellets; ++i)
			{
				FireShot(ShotgunPelletDamage, ShotgunCone);
			}
		}
		else
		{
			PlayBossSound(CarbineSound, GetMuzzleLocation());
			FireShot(CarbineDamage, CarbineCone);
		}
	}
	if (ShotsLeft <= 0 && Now >= NextShotTime)
	{
		SetShieldUp(true);
		SetBossState(EKochBossState::Recover, RecoverTime);
	}
}

void AKochBoss::FireShot(float Damage, float ConeDegrees)
{
	const APawn* Target = FightTarget.Get();
	if (!Target)
	{
		return;
	}
	const FVector Start = GetMuzzleLocation();
	const FVector Aim = Target->GetActorLocation() + FVector(0.0, 0.0, 20.0); // chest
	const FVector Direction = FMath::VRandCone((Aim - Start).GetSafeNormal(), FMath::DegreesToRadians(ConeDegrees));
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochBossShot), true, this);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Direction * 6000.0, Koch::BulletChannel, Params))
	{
		return;
	}
	if (AActor* Victim = Hit.GetActor())
	{
		UGameplayStatics::ApplyPointDamage(Victim, Damage, Direction, Hit, GetController(), this, UDamageType::StaticClass());
	}
	if (ImpactEffects)
	{
		if (UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>())
		{
			Impacts->PlayImpact(*ImpactEffects, Hit, Direction, Cast<APawn>(Hit.GetActor()) ? EKochSurface::Flesh : EKochSurface::Default);
		}
	}
}

void AKochBoss::BeginStagger()
{
	if (AAIController* Brain = Cast<AAIController>(GetController()))
	{
		Brain->StopMovement();
	}
	ShotsLeft = 0;
	SetShieldUp(false); // shield arm thrown wide: open from every side
	VisorLight->SetIntensity(KochBossVisorIdle);
	PlayBossSound(StaggerSound, GetActorLocation());
	if (UKochStatusComponent* Status = GetStatusComponent())
	{
		Status->Stagger(StaggerTime); // agent 1's knife takes down staggered enemies
	}
	if (StaggerMontage)
	{
		if (UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr)
		{
			Anim->Montage_Play(StaggerMontage, 0.6f); // slow, heavy flinch
		}
	}
	SetBossState(EKochBossState::Stagger, StaggerTime);
	UE_LOG(LogKochSimulator, Display, TEXT("Boss: staggered."));
}

////////////////////////////////////////////////////////////////////
// Damage

float AKochBoss::TakeDamage(float Damage, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (!IsAlive() || BossState == EKochBossState::Dormant)
	{
		return Super::TakeDamage(Damage, DamageEvent, EventInstigator, DamageCauser);
	}

	const AActor* Source = (EventInstigator && EventInstigator->GetPawn()) ? EventInstigator->GetPawn() : DamageCauser;
	FHitResult Hit;
	FVector ShotDirection = GetActorForwardVector() * -1.0;
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent& Point = static_cast<const FPointDamageEvent&>(DamageEvent);
		Hit = Point.HitInfo;
		ShotDirection = Point.ShotDirection;
	}
	const bool bOpen = BossState == EKochBossState::Telegraph || BossState == EKochBossState::Stagger;
	const bool bHitShield = Hit.GetComponent() == ShieldMesh;
	if (!bOpen && !bShieldBroken && (bHitShield || (Source && IsFromFront(Source->GetActorLocation()))))
	{
		// Blocked: sparks and a clang, no damage.
		PlayBossSound(ShieldBlockSound, bHitShield ? FVector(Hit.ImpactPoint) : ShieldMesh->GetComponentLocation());
		if (ImpactEffects && bHitShield)
		{
			if (UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>())
			{
				Impacts->PlayImpact(*ImpactEffects, Hit, ShotDirection, EKochSurface::Metal);
			}
		}
		return 0.0f;
	}

	// A knife takedown on the staggered boss takes a big share, and finishes him when he is low.
	if (DamageEvent.DamageTypeClass && DamageEvent.DamageTypeClass->IsChildOf(UKochTakedownDamageType::StaticClass()))
	{
		const float Share = TakedownHealthShare * GetActiveTuning().MaxHealth;
		Damage = (CurrentHP <= Share) ? Damage : Share;
	}

	const bool bWasTelegraph = BossState == EKochBossState::Telegraph;
	if (bShieldBroken)
	{
		Damage *= BrokenShieldDamageScale; // no shield: phase 2 would otherwise melt in seconds
	}
	const float Applied = Super::TakeDamage(Damage, DamageEvent, EventInstigator, DamageCauser);
	if (!IsAlive())
	{
		BossState = EKochBossState::Dead;
		SetActorTickEnabled(false);
		for (const TWeakObjectPtr<AKochK9>& Dog : Dogs)
		{
			if (AKochK9* Alive = Dog.Get())
			{
				FDamageEvent Kill;
				Alive->TakeDamage(10000.0f, Kill, EventInstigator, DamageCauser); // the dogs fall with their handler
			}
		}
		if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
		{
			Narrative->HideBossHealth();
		}
		UE_LOG(LogKochSimulator, Display, TEXT("Boss: defeated."));
		return Applied;
	}
	UpdateHealthBar();
	const float HealthShare = CurrentHP / FMath::Max(GetActiveTuning().MaxHealth, 1.0f);
	if (!bShieldBroken && HealthShare <= ShieldBreakHealth)
	{
		BreakShield(ShotDirection);
	}
	if (!bEnraged && HealthShare <= EnrageHealth)
	{
		Enrage();
	}
	if (bWasTelegraph && Applied > 0.0f)
	{
		BeginStagger(); // hit in his opening
	}
	const float Fraction = CurrentHP / FMath::Max(GetActiveTuning().MaxHealth, 1.0f);
	while (K9HealthThresholds.IsValidIndex(NextK9Threshold) && Fraction <= K9HealthThresholds[NextK9Threshold])
	{
		++NextK9Threshold;
		ReleaseK9();
	}
	return Applied;
}

bool AKochBoss::IsFromFront(const FVector& Source) const
{
	const FVector ToSource = (Source - GetActorLocation()).GetSafeNormal2D();
	return FVector::DotProduct(ToSource, GetActorForwardVector().GetSafeNormal2D()) >= FMath::Cos(FMath::DegreesToRadians(ShieldHalfAngle));
}

////////////////////////////////////////////////////////////////////
// Helpers

void AKochBoss::ReleaseK9()
{
	if (!K9Class)
	{
		return;
	}
	PlayBossSound(WhistleSound, GetActorLocation());
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	const FVector Behind = GetActorLocation() - GetActorForwardVector() * 150.0f + GetActorRightVector() * 80.0f;
	if (AKochK9* Dog = GetWorld()->SpawnActor<AKochK9>(K9Class, Behind, GetActorRotation(), Params))
	{
		Dogs.Add(Dog);
		UE_LOG(LogKochSimulator, Display, TEXT("Boss: K9 released."));
	}
}

void AKochBoss::SetShieldUp(bool bUp)
{
	if (bShieldBroken)
	{
		return; // it lies on the ground
	}
	ShieldMesh->SetRelativeTransform(bUp ? ShieldUpTransform : ShieldDownTransform);
	// Lowered, it must not soak the punish shots.
	ShieldMesh->SetCollisionEnabled(bUp ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
}

void AKochBoss::UpdateHealthBar() const
{
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->SetBossHealth(BossName, FMath::Clamp(CurrentHP / FMath::Max(GetActiveTuning().MaxHealth, 1.0f), 0.0f, 1.0f));
	}
}

void AKochBoss::PlayBossSound(USoundBase* Sound, const FVector& Location) const
{
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Location, 1.0f, 1.0f, 0.0f, SoundAttenuation);
	}
}

bool AKochBoss::HasLineOfSight() const
{
	const APawn* Target = FightTarget.Get();
	if (!Target)
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochBossSight), false, this);
	Params.AddIgnoredActor(Target);
	return !GetWorld()->LineTraceTestByChannel(GetPawnViewLocation(), Target->GetPawnViewLocation(), ECC_Visibility, Params);
}

FVector AKochBoss::GetMuzzleLocation() const
{
	const USkeletalMeshComponent* Gun = Weapon ? Weapon->GetThirdPersonMesh() : nullptr;
	if (Gun && Gun->DoesSocketExist(KochBossMuzzleSocket))
	{
		return Gun->GetSocketLocation(KochBossMuzzleSocket);
	}
	return GetPawnViewLocation() + GetActorForwardVector() * 60.0f - FVector(0.0, 0.0, 30.0);
}

////////////////////////////////////////////////////////////////////
// Phases

void AKochBoss::BreakShield(const FVector& HitDirection)
{
	bShieldBroken = true;
	// the slab drops away as a physics body: the player sees why his shots land now
	ShieldMesh->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	ShieldMesh->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
	ShieldMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	ShieldMesh->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	ShieldMesh->SetSimulatePhysics(true);
	ShieldMesh->AddImpulse((HitDirection.GetSafeNormal2D() * 250.0f + FVector(0.0, 0.0, 150.0)), NAME_None, true);
	if (ShieldBreakSound)
	{
		PlayBossSound(ShieldBreakSound, ShieldMesh->GetComponentLocation());
	}
	else if (ShieldBlockSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, ShieldBlockSound, ShieldMesh->GetComponentLocation(), 1.0f, 0.6f, 0.0f, SoundAttenuation);
	}
	NotifyBossEvent(TEXT("Boss.Phase2"));
	UE_LOG(LogKochSimulator, Display, TEXT("Boss: shield broken (phase 2)."));
}

void AKochBoss::Enrage()
{
	bEnraged = true;
	ReleaseK9(); // one last dog
	NotifyBossEvent(TEXT("Boss.Enraged"));
	UE_LOG(LogKochSimulator, Display, TEXT("Boss: enraged."));
}

void AKochBoss::NotifyBossEvent(FName EventName) const
{
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->NotifyStoryEvent(EventName);
	}
}
