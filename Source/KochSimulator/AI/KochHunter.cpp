// See KochHunter.h. Shot tracing as in AKochBoss::FireShot; the StateTree of a shooter controller is stopped the same way.

#include "AI/KochHunter.h"
#include "AI/KochAwarenessComponent.h"
#include "AI/KochDirectorSubsystem.h"
#include "AI/KochNavigation.h"
#include "Combat/KochCombatTypes.h"
#include "Combat/KochDamageTypes.h"
#include "Combat/KochHealthComponent.h"
#include "Combat/KochHitReactionComponent.h"
#include "Combat/KochImpactEffects.h"
#include "Combat/KochStatusComponent.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "CollisionQueryParams.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	constexpr float KochHunterThink = 0.2f;        // s
	constexpr double KochHunterRepath = 0.6;       // s between move orders while chasing
	constexpr float KochHunterArrive = 150.0f;     // cm: a search goal counts as reached
	constexpr double KochHunterLookAround = 3.0;   // s he stands and listens at a reached hint
	constexpr float KochHunterTakedownScale = 3.0f;
	constexpr float KochHunterInvokerRadius = 3000.0f; // cm of runtime navmesh around him
}

AKochHunter::AKochHunter()
{
	AIControllerClass = AAIController::StaticClass(); // own loop; a BP may keep the shooter controller (its StateTree is stopped)
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	DisplayName = NSLOCTEXT("KochHunter", "Name", "TODO_LORE: the hunter");
}

void AKochHunter::BeginPlay()
{
	Super::BeginPlay();
	ToughnessLeft = Toughness;
	KochNavigation::AddInvoker(*this, KochHunterInvokerRadius);
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->bOrientRotationToMovement = true;
		Move->MaxWalkSpeed = StalkSpeed;
	}
	GetWorldTimerManager().SetTimer(ThinkTimer, this, &AKochHunter::Think, KochHunterThink, true, FMath::FRand() * KochHunterThink);
}

void AKochHunter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(ThinkTimer);
	GetWorldTimerManager().ClearTimer(AttackTimer);
	Super::EndPlay(EndPlayReason);
}

void AKochHunter::StopStateTree()
{
	if (const AController* Brain = GetController())
	{
		if (UStateTreeAIComponent* Tree = Brain->FindComponentByClass<UStateTreeAIComponent>())
		{
			Tree->StopLogic(TEXT("Hunter"));
		}
		bStateTreeStopped = true;
	}
}

APawn* AKochHunter::GetPlayer() const
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	return (Pawn && !Pawn->ActorHasTag(FName("Dead"))) ? Pawn : nullptr;
}

void AKochHunter::SetHunterState(EKochHunterState NewState)
{
	if (HunterState == NewState)
	{
		return;
	}
	HunterState = NewState;
	NextRepathTime = 0.0;
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		const bool bFast = NewState == EKochHunterState::Chase;
		Move->MaxWalkSpeed = bFast ? ChaseSpeed : StalkSpeed;
	}
}

void AKochHunter::MoveTowards(const FVector& Goal, float Speed, double Now)
{
	// every think: the enemy base class resets the walk speed when his awareness changes
	GetCharacterMovement()->MaxWalkSpeed = Speed;
	AAIController* Brain = Cast<AAIController>(GetController());
	if (!Brain || (Now < NextRepathTime && Goal.Equals(CurrentGoal, 100.0)))
	{
		return;
	}
	NextRepathTime = Now + KochHunterRepath;
	CurrentGoal = Goal;
	if (Brain->MoveToLocation(Goal, 60.0f, false, true, true, true) == EPathFollowingRequestResult::Failed)
	{
		Brain->MoveToLocation(Goal, 60.0f, false, false, false, true); // off the navmesh: straight line
	}
}

bool AKochHunter::CanSee(const APawn& Player) const
{
	if (UKochCinematicSubsystem::IsCinematicPlaying(this))
	{
		return false;
	}
	const FVector Eye = GetPawnViewLocation();
	const FVector Target = Player.GetPawnViewLocation();
	const float Distance = FVector::Dist(Eye, Target);
	if (Distance > SightRange)
	{
		return false;
	}
	if (Distance > NearSenseRange)
	{
		const FVector ToTarget = (Target - Eye).GetSafeNormal2D();
		if (FVector::DotProduct(ToTarget, GetActorForwardVector().GetSafeNormal2D()) < FMath::Cos(FMath::DegreesToRadians(SightHalfAngle)))
		{
			return false;
		}
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochHunterSight), false, this);
	Params.AddIgnoredActor(&Player);
	return !GetWorld()->LineTraceTestByChannel(Eye, Target, ECC_Visibility, Params);
}

////////////////////////////////////////////////////////////////////
// Brain

void AKochHunter::Think()
{
	if (!bStateTreeStopped)
	{
		StopStateTree();
	}
	if (!IsAlive() || HunterState == EKochHunterState::Attack)
	{
		return; // the attack timer finishes the strike
	}
	const double Now = GetWorld()->GetTimeSeconds();
	AAIController* Brain = Cast<AAIController>(GetController());

	if (HunterState == EKochHunterState::Downed)
	{
		if (Now >= DownedUntil)
		{
			GetUp();
		}
		return;
	}
	APawn* Player = GetPlayer();
	if (!Player || UKochCinematicSubsystem::IsCinematicPlaying(this) || IsBlinded())
	{
		if (Brain)
		{
			Brain->StopMovement(); // blinded: he staggers about where he stands
		}
		return;
	}

	const UKochDirectorSubsystem* Director = UKochDirectorSubsystem::Get(this);
	if (Director && Director->ShouldHunterRetreat())
	{
		if (HunterState != EKochHunterState::Retreat)
		{
			SetHunterState(EKochHunterState::Retreat);
			if (Brain)
			{
				Brain->ClearFocus(EAIFocusPriority::Gameplay);
			}
		}
		MoveTowards(Director->GetRetreatLocation(), StalkSpeed, Now);
		bSpotted = false;
		return;
	}

	const bool bSees = CanSee(*Player);
	if (bSees)
	{
		LastSeenTime = Now;
		LastSeenLocation = Player->GetActorLocation();
		if (!bSpotted)
		{
			bSpotted = true;
			PlayHunterSound(SpotSound, GetPawnViewLocation());
			if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
			{
				Narrative->NotifyStoryEvent(TEXT("Hunter.Seen")); // music sting, PA, a cutscene if one is authored
			}
		}
	}

	// chase: what he saw, for a few seconds after he lost sight
	if (bSees || Now - LastSeenTime < LoseSightGrace)
	{
		SetHunterState(EKochHunterState::Chase);
		if (Brain)
		{
			Brain->SetFocus(Player);
		}
		const float Distance = FVector::Dist2D(GetActorLocation(), Player->GetActorLocation());
		if (bSees && Distance < BlowRange && Now >= NextBlowTime)
		{
			BeginAttack(EAttack::Blow, *Player);
		}
		else if (bSees && Distance < BlastRange && Distance > BlowRange * 1.5f && Now >= NextBlastTime)
		{
			BeginAttack(EAttack::Blast, *Player);
		}
		else
		{
			MoveTowards(bSees ? Player->GetActorLocation() : LastSeenLocation, ChaseSpeed, Now);
		}
		return;
	}
	if (Brain)
	{
		Brain->ClearFocus(EAIFocusPriority::Gameplay);
	}

	// investigate what he (or a guard's callout) heard
	const UKochAwarenessComponent* Senses = GetAwareness();
	const EKochAwareness Heard = Senses ? Senses->GetState() : EKochAwareness::Unaware;
	if (Senses && Heard != EKochAwareness::Unaware && Senses->GetKnowledgeAge() < 8.0f)
	{
		SetHunterState(EKochHunterState::Investigate);
		MoveTowards(Senses->GetLastKnownLocation(), StalkSpeed * 1.4f, Now);
		return;
	}

	// stalk: the director's area hint, then stand and listen
	SetHunterState(EKochHunterState::Stalk);
	FVector Hint;
	if (Director && Director->GetHunterHint(Hint) && Now >= WaitUntil)
	{
		if (FVector::Dist2D(GetActorLocation(), Hint) < KochHunterArrive)
		{
			WaitUntil = Now + KochHunterLookAround;
			if (Brain)
			{
				Brain->StopMovement();
			}
		}
		else
		{
			MoveTowards(Hint, StalkSpeed, Now);
		}
	}
}

////////////////////////////////////////////////////////////////////
// Attacks

void AKochHunter::BeginAttack(EAttack Kind, APawn& Target)
{
	if (AAIController* Brain = Cast<AAIController>(GetController()))
	{
		Brain->StopMovement();
		Brain->SetFocus(&Target);
	}
	SetHunterState(EKochHunterState::Attack);
	PendingAttack = Kind;
	AttackTarget = &Target;
	const bool bBlast = Kind == EAttack::Blast;
	PlayHunterSound(bBlast ? RackSound : BlowSound, GetActorLocation());
	if (!bBlast && BlowMontage)
	{
		if (UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr)
		{
			Anim->Montage_Play(BlowMontage);
		}
	}
	GetWorldTimerManager().SetTimer(AttackTimer, this, &AKochHunter::ExecuteAttack, bBlast ? BlastWindup : BlowWindup, false);
}

void AKochHunter::ExecuteAttack()
{
	const double Now = GetWorld()->GetTimeSeconds();
	APawn* Target = AttackTarget.Get();
	const EAttack Kind = PendingAttack;
	PendingAttack = EAttack::None;
	if (HunterState != EKochHunterState::Attack)
	{
		return; // knocked down or blinded during the wind-up
	}
	SetHunterState(EKochHunterState::Chase);
	if (!Target || IsBlinded() || UKochCinematicSubsystem::IsCinematicPlaying(this))
	{
		return;
	}
	if (Kind == EAttack::Blast)
	{
		NextBlastTime = Now + BlastCooldown;
		const FVector Start = GetPawnViewLocation() + GetActorForwardVector() * 60.0f - FVector(0.0, 0.0, 30.0);
		PlayHunterSound(BlastSound, Start);
		if (CanSee(*Target)) // broke line of sight during the rack: the blast goes into the wall
		{
			for (int32 i = 0; i < BlastPellets; ++i)
			{
				FireBlastPellet(Start, Target->GetActorLocation() + FVector(0.0, 0.0, 20.0));
			}
		}
		MakeNoise(1.0f, this, Start); // other guards hear him fire
	}
	else
	{
		NextBlowTime = Now + BlowCooldown;
		if (FVector::Dist2D(GetActorLocation(), Target->GetActorLocation()) <= BlowRange * 1.3f)
		{
			const FVector Push = (Target->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
			FHitResult Hit(Target, nullptr, Target->GetActorLocation(), -Push);
			UGameplayStatics::ApplyPointDamage(Target, BlowDamage, Push, Hit, GetController(), this, UKochMeleeDamageType::StaticClass());
			if (ACharacter* Victim = Cast<ACharacter>(Target))
			{
				Victim->LaunchCharacter(Push * BlowPush + FVector(0.0, 0.0, 250.0), true, true);
			}
		}
	}
}

void AKochHunter::FireBlastPellet(const FVector& Start, const FVector& Aim)
{
	const FVector Direction = FMath::VRandCone((Aim - Start).GetSafeNormal(), FMath::DegreesToRadians(BlastCone));
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochHunterBlast), true, this);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Direction * 4000.0, Koch::BulletChannel, Params))
	{
		return;
	}
	if (AActor* Victim = Hit.GetActor())
	{
		UGameplayStatics::ApplyPointDamage(Victim, BlastPelletDamage, Direction, Hit, GetController(), this, UDamageType::StaticClass());
	}
	if (ImpactEffects)
	{
		if (UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>())
		{
			Impacts->PlayImpact(*ImpactEffects, Hit, Direction, Cast<APawn>(Hit.GetActor()) ? EKochSurface::Flesh : EKochSurface::Default);
		}
	}
}

////////////////////////////////////////////////////////////////////
// Damage: never lethal in the prologue

float AKochHunter::TakeDamage(float Damage, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (Damage <= 0.0f || !IsAlive())
	{
		return 0.0f;
	}
	// the zoned description and wound effects of a normal hit, without the health and death path of AShooterNPC
	FKochDamageInfo Info = GetHealthComponent()->DescribeHit(Damage, DamageEvent, EventInstigator);
	GetHitReactionComponent()->PlayWoundEffects(Info);
	if (HunterState == EKochHunterState::Downed)
	{
		return 0.0f;
	}
	float Wear = Info.Damage;
	if (DamageEvent.DamageTypeClass && DamageEvent.DamageTypeClass->IsChildOf(UKochTakedownDamageType::StaticClass()))
	{
		Wear *= KochHunterTakedownScale;
	}
	ToughnessLeft -= Wear;
	if (ToughnessLeft <= 0.0f)
	{
		GoDown();
		return Wear;
	}
	// heavy hits make him flinch; the shooter is no secret any more
	if (Info.Damage >= 40.0f)
	{
		GetHitReactionComponent()->PlayHitReaction(Info);
	}
	if (APawn* Shooter = EventInstigator ? EventInstigator->GetPawn() : nullptr)
	{
		LastSeenTime = GetWorld()->GetTimeSeconds();
		LastSeenLocation = Shooter->GetActorLocation();
	}
	return Wear;
}

void AKochHunter::GoDown()
{
	GetWorldTimerManager().ClearTimer(AttackTimer);
	PendingAttack = EAttack::None;
	if (AAIController* Brain = Cast<AAIController>(GetController()))
	{
		Brain->StopMovement();
		Brain->ClearFocus(EAIFocusPriority::Gameplay);
	}
	SetHunterState(EKochHunterState::Downed);
	DownedUntil = GetWorld()->GetTimeSeconds() + DownedTime;
	PlayHunterSound(DownedSound, GetActorLocation());
	if (UKochStatusComponent* Status = GetStatusComponent())
	{
		Status->Stagger(DownedTime);
	}
	if (DownedMontage)
	{
		if (UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr)
		{
			Anim->Montage_Play(DownedMontage);
		}
	}
	if (UKochDirectorSubsystem* Director = UKochDirectorSubsystem::Get(this))
	{
		Director->ReportHunterDowned();
	}
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
	{
		Narrative->NotifyStoryEvent(TEXT("Hunter.Downed"));
	}
	UE_LOG(LogKochSimulator, Display, TEXT("Hunter: down for %.0f s."), DownedTime);
}

void AKochHunter::GetUp()
{
	ToughnessLeft = Toughness;
	bSpotted = false;
	SetHunterState(EKochHunterState::Retreat); // the director keeps him away for the breather
}

void AKochHunter::PlayHunterSound(USoundBase* Sound, const FVector& Location) const
{
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Location, 1.0f, 1.0f, 0.0f, SoundAttenuation);
	}
}
