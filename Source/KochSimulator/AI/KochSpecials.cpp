// See KochSpecials.h. Shield blocking as in AKochBoss; the charge is plain movement input along a locked direction
// (Tick only while charging), not root motion, so it works with any body until charge clips exist.

#include "AI/KochSpecials.h"
#include "AI/KochNavigation.h"
#include "Combat/KochCombatTypes.h"
#include "Combat/KochDamageTypes.h"
#include "Combat/KochGasCloud.h"
#include "Combat/KochImpactEffects.h"
#include "Combat/KochStatusComponent.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "AI/KochPopulationSubsystem.h"
#include "AIController.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "KochSimulator.h"

namespace
{
	constexpr float KochSpecialThink = 0.2f;        // s
	constexpr double KochSpecialRepath = 0.7;       // s
	constexpr float KochSpecialInvoker = 2500.0f;   // cm of runtime navmesh around each special
	constexpr float KochChargerHitRadius = 140.0f;  // cm from his capsule to the player's
	constexpr double KochChargerWallCheck = 0.3;    // s into the charge before a stall counts as a wall
	constexpr float KochChargerStallSpeed = 250.0f; // cm/s
}

////////////////////////////////////////////////////////////////////
// Base

AKochSpecialBase::AKochSpecialBase()
{
	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
}

void AKochSpecialBase::BeginPlay()
{
	Super::BeginPlay();
	KochNavigation::AddInvoker(*this, KochSpecialInvoker);
	GetWorldTimerManager().SetTimer(ThinkTimer, this, &AKochSpecialBase::ThinkStep, KochSpecialThink, true, FMath::FRand() * KochSpecialThink);
}

void AKochSpecialBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(ThinkTimer);
	Super::EndPlay(EndPlayReason);
}

void AKochSpecialBase::ThinkStep()
{
	if (!bStateTreeStopped)
	{
		// a Blueprint body may keep the shooter controller: its StateTree would fight our loop
		if (const AController* Brain = GetController())
		{
			if (UStateTreeAIComponent* Tree = Brain->FindComponentByClass<UStateTreeAIComponent>())
			{
				Tree->StopLogic(TEXT("Special"));
			}
			bStateTreeStopped = true;
		}
	}
	if (IsAlive())
	{
		Think();
	}
}

APawn* AKochSpecialBase::GetPlayer() const
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	return (Pawn && !Pawn->ActorHasTag(FName("Dead"))) ? Pawn : nullptr;
}

bool AKochSpecialBase::CanSee(const APawn& Player, float Range) const
{
	if (UKochPopulationSubsystem::IsPlayerShielded(this)) // cutscene, respawn grace, the gate beat
	{
		return false;
	}
	const FVector Eye = GetPawnViewLocation();
	const FVector Target = Player.GetPawnViewLocation();
	if (FVector::DistSquared(Eye, Target) > FMath::Square(Range))
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochSpecialSight), false, this);
	Params.AddIgnoredActor(&Player);
	return !GetWorld()->LineTraceTestByChannel(Eye, Target, ECC_Visibility, Params);
}

void AKochSpecialBase::MoveTowards(const FVector& Goal, float Speed)
{
	GetCharacterMovement()->MaxWalkSpeed = Speed; // every step: the enemy base resets it on awareness changes
	AAIController* Brain = Cast<AAIController>(GetController());
	const double Now = GetWorld()->GetTimeSeconds();
	if (!Brain || Now < NextRepathTime)
	{
		return;
	}
	NextRepathTime = Now + KochSpecialRepath;
	if (Brain->MoveToLocation(Goal, 80.0f, false, true, true, true) == EPathFollowingRequestResult::Failed)
	{
		Brain->MoveToLocation(Goal, 80.0f, false, false, false, true);
	}
}

void AKochSpecialBase::PlaySpecialSound(USoundBase* Sound, const FVector& Location) const
{
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Location, 1.0f, 1.0f, 0.0f, SoundAttenuation);
	}
}

bool AKochSpecialBase::IsBusy() const
{
	const UKochStatusComponent* Status = GetStatusComponent();
	return !IsAlive() || IsBlinded() || (Status && !Status->CanAttack()) || UKochCinematicSubsystem::IsCinematicPlaying(this);
}

////////////////////////////////////////////////////////////////////
// Charger

AKochCharger::AKochCharger()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false; // only while charging

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Slab(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Steel(TEXT("/Game/KochSimulator/Greybox/Materials/MI_Steel_Paint_Dark.MI_Steel_Paint_Dark"));
	ShieldMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShieldMesh"));
	ShieldMesh->SetupAttachment(GetCapsuleComponent());
	ShieldMesh->SetStaticMesh(Slab.Object);
	if (Steel.Succeeded())
	{
		ShieldMesh->SetMaterial(0, Steel.Object); // painted steel riot shield (the cube's own material is a grid)
	}
	ShieldMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	ShieldMesh->SetCollisionObjectType(ECC_WorldDynamic);
	ShieldMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	ShieldMesh->SetCollisionResponseToChannel(Koch::BulletChannel, ECR_Block);
	ShieldMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	ShieldMesh->SetCanEverAffectNavigation(false);
	// 6 x 60 x 120 cm riot shield in front of his chest
	ShieldMesh->SetRelativeTransform(FTransform(FRotator::ZeroRotator, FVector(55.0, 0.0, 10.0), FVector(0.06, 0.6, 1.2)));

	DisplayName = NSLOCTEXT("KochSpecials", "Charger", "Riot Unit");
}

void AKochCharger::BeginPlay()
{
	Super::BeginPlay();
	DefaultMaxWalkSpeed = GetCharacterMovement()->MaxWalkSpeed;
	DefaultAcceleration = GetCharacterMovement()->MaxAcceleration;
	NextChargeTime = GetWorld()->GetTimeSeconds() + 2.0;
}

void AKochCharger::SetChargerState(EKochChargerState NewState, float Duration)
{
	ChargerState = NewState;
	StateUntil = GetWorld()->GetTimeSeconds() + Duration;
}

void AKochCharger::SetShieldUp(bool bUp)
{
	ShieldMesh->SetVisibility(true);
	ShieldMesh->SetCollisionEnabled(bUp ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
	// lowered: swung out to his side
	ShieldMesh->SetRelativeTransform(bUp
		? FTransform(FRotator::ZeroRotator, FVector(55.0, 0.0, 10.0), FVector(0.06, 0.6, 1.2))
		: FTransform(FRotator(0.0, -70.0, 20.0), FVector(15.0, -55.0, -30.0), FVector(0.06, 0.6, 1.2)));
}

void AKochCharger::Think()
{
	if (ChargerState == EKochChargerState::Charge)
	{
		return; // Tick runs the charge
	}
	const double Now = GetWorld()->GetTimeSeconds();
	AAIController* Brain = Cast<AAIController>(GetController());
	APawn* Player = GetPlayer();
	if (IsBusy() || !Player)
	{
		if (Brain)
		{
			Brain->StopMovement();
		}
		return;
	}
	switch (ChargerState)
	{
	case EKochChargerState::Dazed:
	case EKochChargerState::Recover:
		if (Now >= StateUntil)
		{
			SetShieldUp(true);
			SetChargerState(EKochChargerState::Approach, 0.0f);
		}
		return;
	case EKochChargerState::Windup:
		if (Now >= StateUntil)
		{
			BeginCharge();
		}
		return;
	default:
		break;
	}

	// approach: close in behind the shield, charge when he has a clear lane
	const float Distance = FVector::Dist2D(GetActorLocation(), Player->GetActorLocation());
	if (Brain)
	{
		Brain->SetFocus(Player);
	}
	if (Now >= NextChargeTime && Distance < ChargeRange && Distance > MinChargeRange && CanSee(*Player, ChargeRange))
	{
		if (Brain)
		{
			Brain->StopMovement();
		}
		ChargeTarget = Player;
		PlaySpecialSound(RoarSound, GetPawnViewLocation());
		SetChargerState(EKochChargerState::Windup, WindupTime);
		return;
	}
	MoveTowards(Player->GetActorLocation(), ApproachSpeed);
}

void AKochCharger::BeginCharge()
{
	const APawn* Target = ChargeTarget.Get();
	if (!Target)
	{
		SetChargerState(EKochChargerState::Recover, 0.5f);
		return;
	}
	// locked at the start: a side-step dodges him (the counterplay)
	ChargeDirection = (Target->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	SetActorRotation(ChargeDirection.Rotation());
	if (AAIController* Brain = Cast<AAIController>(GetController()))
	{
		Brain->StopMovement();
		Brain->ClearFocus(EAIFocusPriority::Gameplay);
	}
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = ChargeSpeed;
	Move->MaxAcceleration = 6000.0f;
	bHitPlayer = false;
	ChargeStartTime = GetWorld()->GetTimeSeconds();
	SetChargerState(EKochChargerState::Charge, MaxChargeTime);
	SetActorTickEnabled(true);
}

void AKochCharger::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (ChargerState != EKochChargerState::Charge)
	{
		SetActorTickEnabled(false);
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (!IsAlive() || IsBusy())
	{
		EndCharge(false);
		return;
	}
	AddMovementInput(ChargeDirection, 1.0f);

	// bowled over: big hit and a shove along his line
	if (APawn* Player = GetPlayer(); Player && !bHitPlayer)
	{
		const FVector ToPlayer = Player->GetActorLocation() - GetActorLocation();
		if (ToPlayer.Size2D() < KochChargerHitRadius + 40.0f && FMath::Abs(ToPlayer.Z) < 150.0f
			&& FVector::DotProduct(ToPlayer.GetSafeNormal2D(), ChargeDirection) > 0.3f)
		{
			bHitPlayer = true;
			FHitResult Hit(Player, nullptr, Player->GetActorLocation(), -ChargeDirection);
			UGameplayStatics::ApplyPointDamage(Player, ImpactDamage, ChargeDirection, Hit, GetController(), this, UKochMeleeDamageType::StaticClass());
			if (ACharacter* Victim = Cast<ACharacter>(Player))
			{
				Victim->LaunchCharacter(ChargeDirection * ImpactPush + FVector(0.0, 0.0, 320.0), true, true);
			}
			PlaySpecialSound(ImpactSound, Player->GetActorLocation());
			EndCharge(false);
			return;
		}
	}
	// a wall (or anything) stopped him: dazed with the shield down
	if (Now - ChargeStartTime > KochChargerWallCheck && GetVelocity().Size2D() < KochChargerStallSpeed)
	{
		PlaySpecialSound(ImpactSound, GetActorLocation() + ChargeDirection * 60.0f);
		EndCharge(true);
		return;
	}
	if (Now >= StateUntil)
	{
		EndCharge(false);
	}
}

void AKochCharger::EndCharge(bool bHitWall)
{
	SetActorTickEnabled(false);
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = DefaultMaxWalkSpeed;
	Move->MaxAcceleration = DefaultAcceleration;
	Move->StopMovementImmediately();
	NextChargeTime = GetWorld()->GetTimeSeconds() + ChargeCooldown;
	if (bHitWall)
	{
		SetShieldUp(false);
		if (UKochStatusComponent* Status = GetStatusComponent())
		{
			Status->Stagger(DazedTime); // the knife takedown works on him now
		}
		SetChargerState(EKochChargerState::Dazed, DazedTime);
	}
	else
	{
		SetChargerState(EKochChargerState::Recover, 0.8f);
	}
}

float AKochCharger::TakeDamage(float Damage, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent& Point = static_cast<const FPointDamageEvent&>(DamageEvent);
		if (Point.HitInfo.GetComponent() == ShieldMesh)
		{
			PlaySpecialSound(ShieldBlockSound, Point.HitInfo.ImpactPoint);
			if (ImpactEffects)
			{
				if (UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>())
				{
					Impacts->PlayImpact(*ImpactEffects, Point.HitInfo, Point.ShotDirection, EKochSurface::Metal);
				}
			}
			return 0.0f;
		}
	}
	const float Applied = Super::TakeDamage(Damage, DamageEvent, EventInstigator, DamageCauser);
	if (!IsAlive() && ShieldMesh->GetAttachParent())
	{
		SetActorTickEnabled(false);
		// the shield falls out of his hands (a physics body), it does not stay standing where he was
		ShieldMesh->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
		ShieldMesh->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
		ShieldMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		ShieldMesh->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		ShieldMesh->SetSimulatePhysics(true);
		ShieldMesh->AddImpulse(GetActorForwardVector() * 120.0f + FVector(0.0, 0.0, 60.0), NAME_None, true);
	}
	return Applied;
}

////////////////////////////////////////////////////////////////////
// Gasser

AKochGasser::AKochGasser()
{
	GrenadeClass = AKochGasGrenade::StaticClass();
	DeathCloudClass = AKochGasCloud::StaticClass();
	DisplayName = NSLOCTEXT("KochSpecials", "Gasser", "Gas Grenadier");
}

void AKochGasser::Think()
{
	const double Now = GetWorld()->GetTimeSeconds();
	AAIController* Brain = Cast<AAIController>(GetController());
	APawn* Player = GetPlayer();
	if (IsBusy() || !Player)
	{
		if (Brain)
		{
			Brain->StopMovement();
		}
		return;
	}
	if (NextThrowTime <= 0.0)
	{
		NextThrowTime = Now + FMath::FRandRange(2.0f, 4.0f); // first throw soon after he appears
	}
	const FVector Self = GetActorLocation();
	const FVector ToPlayer = Player->GetActorLocation() - Self;
	const float Distance = ToPlayer.Size2D();
	const bool bSees = CanSee(*Player, ThrowRange);
	if (Brain)
	{
		Brain->SetFocus(Player);
	}
	if (bSees && Now >= NextThrowTime && Distance < ThrowRange)
	{
		Throw(*Player);
		NextThrowTime = Now + FMath::FRandRange(ThrowIntervalMin, ThrowIntervalMax);
		return;
	}
	// keep the band: back off when close, close in when far or blind to him
	if (Distance < PreferredMin)
	{
		MoveTowards(Self - ToPlayer.GetSafeNormal2D() * 600.0f, MoveSpeed);
	}
	else if (Distance > PreferredMax || !bSees)
	{
		MoveTowards(Player->GetActorLocation(), MoveSpeed);
	}
	else if (Brain)
	{
		Brain->StopMovement();
	}
}

void AKochGasser::Throw(const APawn& Player)
{
	if (!GrenadeClass)
	{
		return;
	}
	// lead the target a little: gas lands where he is going
	const FVector Target = Player.GetActorLocation() + Player.GetVelocity() * 0.6f - FVector(0.0, 0.0, 80.0);
	const FVector Hand = GetPawnViewLocation() + GetActorForwardVector() * 40.0f + FVector(0.0, 0.0, 20.0);
	FActorSpawnParameters Params;
	Params.Instigator = this;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AKochGasGrenade* Grenade = GetWorld()->SpawnActor<AKochGasGrenade>(GrenadeClass, Hand, GetActorRotation(), Params))
	{
		if (!Grenade->LaunchAt(Target))
		{
			Grenade->Destroy();
			return;
		}
		PlaySpecialSound(ThrowSound, Hand);
	}
}

float AKochGasser::TakeDamage(float Damage, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	const float Applied = Super::TakeDamage(Damage, DamageEvent, EventInstigator, DamageCauser);
	if (!IsAlive() && !bBurst && DeathCloudClass)
	{
		bBurst = true; // his own canisters rupture
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		GetWorld()->SpawnActor<AKochGasCloud>(DeathCloudClass, GetActorLocation() - FVector(0.0, 0.0, 60.0), FRotator::ZeroRotator, Params);
	}
	return Applied;
}
