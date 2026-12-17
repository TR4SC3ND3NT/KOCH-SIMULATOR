// See KochHookAIController.h.

#include "KochHookAIController.h"
#include "KochAwarenessComponent.h"
#include "KochHookEnemy.h"
#include "Engine/World.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Sight.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "TimerManager.h"

namespace
{
	constexpr float ThinkInterval = 0.1f;  // s
	constexpr float RepathInterval = 2.0f; // s; retries a move that failed or got blocked
	constexpr float BossRepathInterval = 0.5f;
	constexpr float AcceptanceRadius = 80.0f;
	constexpr float QuietSpeedScale = 0.55f; // walking while suspicious or searching
}

AKochHookAIController::AKochHookAIController()
{
	// The senses must exist when the component registers; the awareness component then sets ranges from the pawn's tuning.
	UAIPerceptionComponent* Senses = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("HookPerception"));
	UAISenseConfig_Sight* Sight = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("HookSight"));
	UAISenseConfig_Hearing* Hearing = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("HookHearing"));
	Sight->DetectionByAffiliation.bDetectEnemies = Hearing->DetectionByAffiliation.bDetectEnemies = true;
	Sight->DetectionByAffiliation.bDetectNeutrals = Hearing->DetectionByAffiliation.bDetectNeutrals = true;
	Sight->DetectionByAffiliation.bDetectFriendlies = Hearing->DetectionByAffiliation.bDetectFriendlies = true;
	Senses->ConfigureSense(*Sight);
	Senses->ConfigureSense(*Hearing);
	Senses->SetDominantSense(UAISense_Sight::StaticClass());
	SetPerceptionComponent(*Senses);
}

void AKochHookAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	GetWorldTimerManager().SetTimer(ThinkTimer, this, &AKochHookAIController::Think, ThinkInterval, true);
}

void AKochHookAIController::OnUnPossess()
{
	GetWorldTimerManager().ClearTimer(ThinkTimer);
	Super::OnUnPossess();
}

void AKochHookAIController::Think()
{
	AKochHookEnemy* Enemy = Cast<AKochHookEnemy>(GetPawn());
	const UKochAwarenessComponent* Senses = Enemy ? Enemy->GetAwareness() : nullptr;
	if (!Senses || !Enemy->IsAlive())
	{
		StopMovement();
		return;
	}

	const EKochAwareness State = Senses->GetState();
	AActor* Target = Senses->GetTarget();
	if (Target && (State == EKochAwareness::Engage || Enemy->IsHooking()))
	{
		SetFocus(Target);
	}
	else
	{
		ClearFocus(EAIFocusPriority::Gameplay);
	}

	if (Enemy->IsHooking())
	{
		if (!bStopped)
		{
			StopMovement();
			bStopped = true;
		}
		return;
	}

	Enemy->SetMoveSpeedScale(State == EKochAwareness::Suspicious || State == EKochAwareness::Search ? QuietSpeedScale : 1.0f);
	const double Now = GetWorld()->GetTimeSeconds();
	// a boss does not lie in wait round the corner: he comes
	const bool bStraight = Enemy->IsBossBody() && Target && (State == EKochAwareness::Engage || State == EKochAwareness::Hunt);
	if (bStopped || Senses->GetGoalSerial() != LastGoalSerial || Now - LastMoveTime > (bStraight ? BossRepathInterval : RepathInterval))
	{
		bStopped = false;
		LastGoalSerial = Senses->GetGoalSerial();
		LastMoveTime = Now;
		MoveToLocation(bStraight ? Target->GetActorLocation() : Senses->GetMoveGoal(), AcceptanceRadius, /*bStopOnOverlap*/ true, /*bUsePathfinding*/ true,
			/*bProjectDestinationToNavigation*/ true, /*bCanStrafe*/ true);
	}
}
