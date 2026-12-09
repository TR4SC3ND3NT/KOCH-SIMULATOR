// See KochStateTreeTasks.h.

#include "KochStateTreeTasks.h"
#include "KochEnemyCharacter.h"
#include "KochSquadSubsystem.h"
#include "KochDifficultySubsystem.h"
#include "KochAwarenessComponent.h"
#include "KochPopulationSubsystem.h"
#include "Combat/KochStatusComponent.h"
#include "StateTreeExecutionContext.h"
#include "AIController.h"
#include "NavigationSystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"

namespace
{
	UKochSquadSubsystem* GetSquad(const AActor* Actor)
	{
		const UWorld* World = Actor ? Actor->GetWorld() : nullptr;
		return World ? World->GetSubsystem<UKochSquadSubsystem>() : nullptr;
	}

	/** True when the enemy moves slowly enough for an accurate CS-style shot. */
	bool IsAccurateSpeed(const AKochEnemyCharacter& Character)
	{
		const FKochEnemyTuning& Tuning = Character.GetActiveTuning();
		return Character.GetVelocity().Size2D() <= Tuning.AccurateSpeedRatio * Tuning.RunSpeed;
	}

	/** Alive and not blinded (pepper spray): a blinded enemy holds fire. */
	bool KochTaskCanFight(const AKochEnemyCharacter& Character)
	{
		const UKochStatusComponent* Status = Character.GetStatusComponent(); // staggered, surrendered, downed, disarmed
		return Character.IsAlive() && !Character.IsBlinded() && (!Status || Status->CanAttack())
			&& !UKochPopulationSubsystem::IsPlayerShielded(&Character);
	}

	/** Unbound Target input -> the player this enemy is aware of. */
	void ResolveTarget(TObjectPtr<AActor>& Target, const AKochEnemyCharacter* Character)
	{
		if (!Target && Character && Character->GetAwareness())
		{
			Target = Character->GetAwareness()->GetTarget();
		}
	}
}

////////////////////////////////////////////////////////////////////
// Awareness condition

bool FStateTreeKochAwarenessCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	const UKochAwarenessComponent* Awareness = Data.Character ? Data.Character->GetAwareness() : nullptr;
	return Awareness && ((Awareness->GetState() == Data.State) != Data.bInvert);
}

#if WITH_EDITOR
FText FStateTreeKochAwarenessCondition::GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView, const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting /*= EStateTreeNodeFormatting::Text*/) const
{
	const FInstanceDataType* Data = InstanceDataView.GetPtr<FInstanceDataType>();
	const FText StateName = Data ? StaticEnum<EKochAwareness>()->GetDisplayValueAsText(Data->State) : FText::GetEmpty();
	const bool bInvert = Data && Data->bInvert;
	return FText::Format(FText::FromString(bInvert ? "<b>Awareness is not</b> {0}" : "<b>Awareness is</b> {0}"), StateName);
}
#endif

////////////////////////////////////////////////////////////////////
// Role condition

bool FStateTreeKochRoleCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	return Data.Character && ((Data.Character->GetRole() == Data.Role) != Data.bInvert);
}

#if WITH_EDITOR
FText FStateTreeKochRoleCondition::GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView, const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting /*= EStateTreeNodeFormatting::Text*/) const
{
	const FInstanceDataType* Data = InstanceDataView.GetPtr<FInstanceDataType>();
	const FText RoleName = Data ? StaticEnum<EKochGhostRole>()->GetDisplayValueAsText(Data->Role) : FText::GetEmpty();
	const bool bInvert = Data && Data->bInvert;
	return FText::Format(FText::FromString(bInvert ? "<b>Role is not</b> {0}" : "<b>Role is</b> {0}"), RoleName);
}
#endif

////////////////////////////////////////////////////////////////////
// Move to awareness goal

namespace
{
	void MoveToGoal(FStateTreeKochMoveToGoalInstanceData& Data, const UKochAwarenessComponent& Awareness)
	{
		Data.Controller->MoveToLocation(Awareness.GetMoveGoal(), Data.AcceptanceRadius, /*bStopOnOverlap*/ true, /*bUsePathfinding*/ true,
			/*bProjectDestinationToNavigation*/ true, /*bCanStrafe*/ true);
		Data.LastGoalSerial = Awareness.GetGoalSerial();
		Data.TimeSinceMove = 0.0f;
	}
}

EStateTreeRunStatus FStateTreeKochMoveToGoalTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	const UKochAwarenessComponent* Awareness = Data.Character ? Data.Character->GetAwareness() : nullptr;
	if (!Awareness || !Data.Controller)
	{
		return EStateTreeRunStatus::Failed;
	}
	Data.Character->SetMoveSpeedScale(Data.SpeedScale);
	if (Data.bFaceTarget && Awareness->GetTarget())
	{
		Data.Controller->SetFocus(Awareness->GetTarget());
	}
	MoveToGoal(Data, *Awareness);
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FStateTreeKochMoveToGoalTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	const UKochAwarenessComponent* Awareness = Data.Character ? Data.Character->GetAwareness() : nullptr;
	if (!Awareness || !Data.Controller)
	{
		return EStateTreeRunStatus::Failed;
	}
	Data.TimeSinceMove += DeltaTime;
	// Re-path on a new goal; retry every 2 s in case a move failed or got blocked.
	if (Awareness->GetGoalSerial() != Data.LastGoalSerial || Data.TimeSinceMove > 2.0f)
	{
		MoveToGoal(Data, *Awareness);
	}
	return EStateTreeRunStatus::Running;
}

void FStateTreeKochMoveToGoalTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (Data.Character)
	{
		Data.Character->SetMoveSpeedScale(1.0f);
	}
	if (Data.Controller)
	{
		Data.Controller->StopMovement();
		if (Data.bFaceTarget)
		{
			Data.Controller->ClearFocus(EAIFocusPriority::Gameplay);
		}
	}
}

#if WITH_EDITOR
FText FStateTreeKochMoveToGoalTask::GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView, const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting /*= EStateTreeNodeFormatting::Text*/) const
{
	return FText::FromString("<b>Move To Awareness Goal</b>");
}
#endif

////////////////////////////////////////////////////////////////////
// Shoot burst

EStateTreeRunStatus FStateTreeKochShootBurstTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	ResolveTarget(Data.Target, Data.Character);
	if (!Data.Character || !Data.Target || !KochTaskCanFight(*Data.Character))
	{
		return EStateTreeRunStatus::Failed;
	}
	Data.Elapsed = 0.0f;
	Data.bFiring = false;
	Data.bHasToken = false;
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FStateTreeKochShootBurstTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!Data.Character || !Data.Target || !KochTaskCanFight(*Data.Character))
	{
		return EStateTreeRunStatus::Failed;
	}

	Data.Elapsed += DeltaTime;
	const float ReactionTime = Data.Character->GetActiveTuning().ReactionTime;

	if (!Data.bFiring)
	{
		if (Data.Elapsed < ReactionTime)
		{
			return EStateTreeRunStatus::Running;
		}
		UKochSquadSubsystem* Squad = GetSquad(Data.Character);
		Data.bHasToken = !Squad || Squad->TryAcquireFireToken(Data.Character);
		if (!Data.bHasToken)
		{
			return EStateTreeRunStatus::Failed; // too many shooters right now: reposition instead
		}
		Data.Character->StartShooting(Data.Target);
		Data.bFiring = true;
		return EStateTreeRunStatus::Running;
	}

	const float Burst = Data.Character->GetBurstDuration() > 0.0f ? Data.Character->GetBurstDuration() : Data.BurstDuration;
	return (Data.Elapsed >= ReactionTime + Burst) ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

void FStateTreeKochShootBurstTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!Data.Character)
	{
		return;
	}
	if (Data.bFiring)
	{
		Data.Character->StopShooting();
		Data.bFiring = false;
	}
	if (Data.bHasToken)
	{
		if (UKochSquadSubsystem* Squad = GetSquad(Data.Character))
		{
			Squad->ReleaseFireToken(Data.Character);
		}
		Data.bHasToken = false;
	}
}

////////////////////////////////////////////////////////////////////
// CS peek

namespace
{
	constexpr float DuelDuration = 4.0f;        // s of strafe-stop-shoot before the tree may reposition
	constexpr float StrafeTimeMin = 0.15f;      // s, short AD-AD strafes
	constexpr float StrafeTimeMax = 0.45f;
	constexpr float TapBurstMin = 0.11f;        // s, 2 AK rounds at 600 RPM
	constexpr float TapBurstMax = 0.32f;        // s, 4 rounds
	constexpr float CrouchChance = 0.35f;       // per burst inside CrouchSprayRange
	constexpr float RepeatSideChance = 0.2f;    // sometimes strafes the same way again, so he is less predictable
	constexpr float NoSightTimeout = 0.35f;     // s stopped without seeing the target before strafing again
	constexpr float StrafeProbe = 80.0f;        // cm ahead that must still be on the navmesh

	void SetStep(FStateTreeKochPeekInstanceData& Data, EKochPeekStep Step)
	{
		Data.Step = Step;
		Data.StepTime = 0.0f;
	}

	void EndBurst(FStateTreeKochPeekInstanceData& Data)
	{
		if (Data.bFiring)
		{
			Data.Character->StopShooting();
			Data.bFiring = false;
		}
		if (Data.bHasToken)
		{
			if (UKochSquadSubsystem* Squad = GetSquad(Data.Character))
			{
				Squad->ReleaseFireToken(Data.Character);
			}
			Data.bHasToken = false;
		}
	}

	/** Unit vector to the left or right of the line to the target. */
	FVector SideDirection(const FStateTreeKochPeekInstanceData& Data)
	{
		const FVector ToTarget = (Data.Target->GetActorLocation() - Data.Character->GetActorLocation()).GetSafeNormal2D();
		return FVector::CrossProduct(ToTarget, FVector::UpVector) * Data.StrafeSign;
	}

	void BeginStrafe(FStateTreeKochPeekInstanceData& Data)
	{
		Data.StrafeSign = (FMath::FRand() < RepeatSideChance) ? Data.StrafeSign : -Data.StrafeSign;
		Data.StrafeTime = FMath::FRandRange(StrafeTimeMin, StrafeTimeMax);
		SetStep(Data, EKochPeekStep::MoveOut);
	}

	/** False at a wall or ledge: the navmesh ends there. */
	bool CanStrafe(const AKochEnemyCharacter& Character, const FVector& Direction)
	{
		const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Character.GetWorld());
		FNavLocation Unused;
		return !Nav || Nav->ProjectPointToNavigation(Character.GetActorLocation() + Direction * StrafeProbe, Unused, FVector(40.0, 40.0, 200.0));
	}
}

EStateTreeRunStatus FStateTreeKochPeekTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	ResolveTarget(Data.Target, Data.Character);
	if (!Data.Character || !Data.Controller || !Data.Target || !KochTaskCanFight(*Data.Character))
	{
		return EStateTreeRunStatus::Failed;
	}

	Data.bFiring = false;
	Data.bHasToken = false;
	Data.bReacted = false;
	Data.DuelTime = 0.0f;
	Data.StrafeSign = FMath::RandBool() ? 1.0f : -1.0f;

	// The duel drives movement with raw input (like WASD), so no path may be active; he keeps facing the target.
	Data.Controller->StopMovement();
	Data.Controller->SetFocus(Data.Target);
	UCharacterMovementComponent* Move = Data.Character->GetCharacterMovement();
	Data.bWasOrientingToMovement = Move->bOrientRotationToMovement;
	Data.bWasUsingDesiredRotation = Move->bUseControllerDesiredRotation;
	Move->bOrientRotationToMovement = false;
	Move->bUseControllerDesiredRotation = true;

	BeginStrafe(Data);
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FStateTreeKochPeekTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!Data.Character || !Data.Controller || !Data.Target || !KochTaskCanFight(*Data.Character))
	{
		return EStateTreeRunStatus::Failed;
	}

	Data.StepTime += DeltaTime;
	Data.DuelTime += DeltaTime;
	const UKochAwarenessComponent* Awareness = Data.Character->GetAwareness();
	static const FName DeadTag(TEXT("Dead")); // AShooterCharacter::DeathTag: no shooting at the body
	const bool bSeesTarget = Awareness && Awareness->HasLineOfSight() && !Data.Target->ActorHasTag(DeadTag);

	switch (Data.Step)
	{
	case EKochPeekStep::MoveOut: // strafe
	{
		FVector Side = SideDirection(Data);
		if (!CanStrafe(*Data.Character, Side))
		{
			Data.StrafeSign = -Data.StrafeSign;
			Side = -Side;
		}
		Data.Character->AddMovementInput(Side);
		if (Data.StepTime >= Data.StrafeTime)
		{
			SetStep(Data, EKochPeekStep::Stop);
		}
		break;
	}

	case EKochPeekStep::Stop: // counter-strafe: full input against the velocity until shots are accurate (~80 ms)
		if (IsAccurateSpeed(*Data.Character) || Data.StepTime >= Data.StopTimeout)
		{
			SetStep(Data, EKochPeekStep::React);
		}
		else
		{
			Data.Character->AddMovementInput(-Data.Character->GetVelocity().GetSafeNormal2D());
		}
		break;

	case EKochPeekStep::React:
	{
		// Reaction time applies to the first shot of a duel only; after that he fires as soon as he has stopped.
		const bool bReady = Data.bReacted || Data.DuelTime >= Data.Character->GetActiveTuning().ReactionTime;
		if (!bSeesTarget || !bReady)
		{
			if (Data.StepTime >= NoSightTimeout && bReady)
			{
				if (Data.DuelTime >= DuelDuration)
				{
					return EStateTreeRunStatus::Succeeded;
				}
				BeginStrafe(Data);
			}
			break;
		}
		UKochSquadSubsystem* Squad = GetSquad(Data.Character);
		Data.bHasToken = !Squad || Squad->TryAcquireFireToken(Data.Character);
		if (!Data.bHasToken)
		{
			return EStateTreeRunStatus::Succeeded; // too many shooters right now: reposition instead
		}
		const bool bCrouch = FVector::Dist2D(Data.Character->GetActorLocation(), Data.Target->GetActorLocation()) < Data.CrouchSprayRange
			&& FMath::FRand() < CrouchChance;
		if (bCrouch)
		{
			Data.Character->Crouch();
		}
		Data.BurstDuration = bCrouch ? Data.CrouchSprayBurst : FMath::FRandRange(TapBurstMin, TapBurstMax);
		Data.bReacted = true;
		Data.Character->StartShooting(Data.Target);
		Data.bFiring = true;
		SetStep(Data, EKochPeekStep::Fire);
		break;
	}

	case EKochPeekStep::Fire:
		if (Data.StepTime >= Data.BurstDuration || !bSeesTarget)
		{
			EndBurst(Data);
			Data.Character->UnCrouch();
			if (Data.DuelTime >= DuelDuration)
			{
				return EStateTreeRunStatus::Succeeded;
			}
			BeginStrafe(Data);
		}
		break;

	case EKochPeekStep::MoveBack: // unused; kept so saved StateTree data stays valid
		return EStateTreeRunStatus::Succeeded;
	}
	return EStateTreeRunStatus::Running;
}

void FStateTreeKochPeekTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!Data.Character)
	{
		return;
	}
	EndBurst(Data);
	if (Data.Character->bIsCrouched)
	{
		Data.Character->UnCrouch();
	}
	if (UCharacterMovementComponent* Move = Data.Character->GetCharacterMovement())
	{
		Move->bOrientRotationToMovement = Data.bWasOrientingToMovement;
		Move->bUseControllerDesiredRotation = Data.bWasUsingDesiredRotation;
	}
	if (Data.Controller)
	{
		// Otherwise he keeps tracking the player's true position through walls after Engage ends.
		Data.Controller->ClearFocus(EAIFocusPriority::Gameplay);
	}
}
