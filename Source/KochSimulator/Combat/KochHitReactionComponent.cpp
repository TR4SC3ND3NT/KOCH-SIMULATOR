// See KochHitReactionComponent.h.

#include "Combat/KochHitReactionComponent.h"
#include "Combat/KochDamageTypes.h"
#include "Combat/KochGore.h"
#include "Combat/KochImpactEffects.h"
#include "Combat/KochKillFeel.h"
#include "Combat/KochVoice.h"
#include "HAL/IConsoleManager.h"
#include "KochSimulator.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarKochMaxCorpses(
		TEXT("koch.MaxCorpses"), 24,
		TEXT("Bodies left in the world; past this the oldest one not on screen goes (each is five skinned meshes to draw)."),
		ECVF_Default);

	template <typename T>
	T* PickRandomReaction(const TArray<TObjectPtr<T>>& Pool)
	{
		return Pool.Num() > 0 ? Pool[FMath::RandHelper(Pool.Num())].Get() : nullptr;
	}

	/** A head is pushed less than the body part the same round would move: a snap, not a whiplash. */
	constexpr float HitReactHeadPushScale = 0.6f;
	constexpr float HitReactLegPushScale = 1.6f;

	const FName HitReactChestBone("spine_02");
	const FName HitReactHeadBone("head");
	const FName HitReactNeckBone("neck_01");
	const FName HitReactKnees[] = { FName("calf_l"), FName("calf_r") };

	/** Ticks a fresh ragdoll is held at its carried speed before the pushes: the first runs before any physics step. */
	constexpr int32 HitReactSettleFrames = 3;

	/** Exit trace length through a body (cm): wider than any torso. */
	constexpr float HitReactExitTraceLength = 70.0f;

	void PrintCombatStats(UWorld* World)
	{
		if (!World)
		{
			return;
		}
		int32 Decals = 0, Pools = 0, RecentFX = 0, Simulating = 0, Frozen = 0, Dying = 0, Voices = 0;
		if (UKochImpactSubsystem* Impacts = World->GetSubsystem<UKochImpactSubsystem>())
		{
			Impacts->GetStats(Decals, Pools, RecentFX);
		}
		if (UKochCorpseSubsystem* Corpses = World->GetSubsystem<UKochCorpseSubsystem>())
		{
			Corpses->GetStats(Simulating, Frozen, Dying);
		}
		if (UKochVoiceSubsystem* Voice = World->GetSubsystem<UKochVoiceSubsystem>())
		{
			Voices = Voice->GetNumActive();
		}
		UE_LOG(LogKochSimulator, Display, TEXT("koch.CombatStats: decals %d/128, pools %d/24, Niagara starts last second %d/24, ragdolls simulating %d (cap 6 + %d dying), frozen corpses %d (cap 24 total), dying %d/3, voices %d/4"),
			Decals, Pools, RecentFX, Simulating, Dying, Frozen, Dying, Voices);
	}

	FAutoConsoleCommandWithWorld GKochCombatStatsCommand(
		TEXT("koch.CombatStats"),
		TEXT("Logs the live counts of the combat caps: decals, blood pools, Niagara starts, ragdolls, frozen corpses, dying men, voices."),
		FConsoleCommandWithWorldDelegate::CreateStatic(&PrintCombatStats));
}

UKochHitReactionComponent::UKochHitReactionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// drives the physical animation (see DrivePhysicalAnimation): before physics, after the mesh's animation (prerequisite set in BeginPlay)
	PrimaryComponentTick.TickGroup = TG_PrePhysics;

	ReactionSet = TSoftObjectPtr<UKochHitReactionSet>(FSoftObjectPath(TEXT("/Game/KochSimulator/Combat/DA_KochHitReactions.DA_KochHitReactions")));

	// world-space targets: the simulated bodies chase the animated pose. Strengths from Epic's physical animation docs.
	FlinchDrive.bIsLocalSimulation = false;
	FlinchDrive.OrientationStrength = 1000.0f;
	FlinchDrive.AngularVelocityStrength = 100.0f;
	FlinchDrive.PositionStrength = 1000.0f;
	FlinchDrive.VelocityStrength = 100.0f;

	// joint space, orientation only: the limbs keep the death clip's shape while their strength fades, but nothing holds the body
	// where the clip is (world-space position motors dragged it metres along the clip's own motion)
	DeathDrive.bIsLocalSimulation = true;
	DeathDrive.OrientationStrength = 250.0f;
	DeathDrive.AngularVelocityStrength = 25.0f;
	DeathDrive.PositionStrength = 0.0f;
	DeathDrive.VelocityStrength = 0.0f;
}

void UKochHitReactionComponent::BeginPlay()
{
	Super::BeginPlay();

	// one shared asset: loaded by the first enemy, a lookup for the rest. Checked first so a missing asset is not an error.
	Reactions = ReactionSet.Get();
	if (!Reactions && !ReactionSet.IsNull() && FPackageName::DoesPackageExist(ReactionSet.ToSoftObjectPath().GetLongPackageName()))
	{
		Reactions = ReactionSet.LoadSynchronous();
	}

	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	Mesh = Character ? Character->GetMesh() : GetOwner()->FindComponentByClass<USkeletalMeshComponent>();
	bHasBodies = Mesh && Mesh->GetSkeletalMeshAsset() && Mesh->GetPhysicsAsset();
	if (!bHasBodies)
	{
		// no hit zones: bullets keep hitting the capsule
		return;
	}

	// bullets must reach the physics-asset bodies (hit zones), so the capsule lets them through
	if (Character)
	{
		Character->GetCapsuleComponent()->SetCollisionResponseToChannel(Koch::BulletChannel, ECR_Ignore);
	}

	// simulating bodies need physics collision (CharacterMesh is query-only). Loose physics bodies are ignored,
	// so a living character never kicks corpses, cases or dropped guns around.
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Mesh->SetCollisionResponseToChannel(Koch::BulletChannel, ECR_Block);
	Mesh->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);

	PrepareRagdoll();

	PhysicalAnimation = NewObject<UPhysicalAnimationComponent>(GetOwner(), TEXT("KochPhysicalAnimation"));
	PhysicalAnimation->RegisterComponent();
	PhysicalAnimation->SetSkeletalMeshComponent(Mesh);
	// its own tick is replaced by ours (DrivePhysicalAnimation), which runs after the mesh and checks the mesh's pose first
	PhysicalAnimation->SetComponentTickEnabled(false);
	AddTickPrerequisiteComponent(Mesh);
}

void UKochHitReactionComponent::PrepareRagdoll() const
{
	for (FConstraintInstance* Joint : Mesh->Constraints)
	{
		if (!Joint || Joint->IsTerminated())
		{
			continue;
		}
		// ConstraintBone1 is the child, ConstraintBone2 the parent: the child's nearest ancestor with a body must be that parent
		FName ParentBody = NAME_None;
		for (FName Bone = Mesh->GetParentBone(Joint->ConstraintBone1); !Bone.IsNone(); Bone = Mesh->GetParentBone(Bone))
		{
			if (Mesh->GetBodyInstance(Bone))
			{
				ParentBody = Bone;
				break;
			}
		}
		if (ParentBody != Joint->ConstraintBone2)
		{
			// a loop: it fights the chain (stiff legs that never fold, then energy that throws the body)
			Joint->TermConstraint();
			continue;
		}
		// drives toward the reference pose hold a dead man up like a statue; what is left of a joint is friction
		Joint->SetOrientationDriveSLERP(false);
		Joint->SetOrientationDriveTwistAndSwing(false, false);
		Joint->SetAngularDriveMode(EAngularDriveMode::SLERP);
		Joint->SetAngularDriveAccelerationMode(true);
		Joint->SetAngularVelocityTarget(FVector::ZeroVector);
		Joint->SetAngularVelocityDriveSLERP(true);
		Joint->SetAngularDriveParams(0.0f, RagdollJointFriction, 0.0f);
	}
	for (FBodyInstance* Body : Mesh->Bodies)
	{
		if (Body && Body->IsValidBodyInstance())
		{
			Body->SetMaxDepenetrationVelocity(RagdollMaxDepenetration);
			Body->SetMaxAngularVelocityInRadians(FMath::DegreesToRadians(RagdollMaxSpin), /*bAddToCurrent*/ false);
			// hands, feet, toes, head: small and fast enough to pass through the floor in one frame
			if (Body->GetBodyMass() < 4.0f)
			{
				Body->SetUseCCD(true);
			}
		}
	}
}

void UKochHitReactionComponent::PushBody(FName Bone, const FVector& Direction, float Speed, const FVector& Location) const
{
	if (const FBodyInstance* Body = Mesh->GetBodyInstance(Bone); Body && Speed > 0.0f)
	{
		Mesh->AddImpulseAtLocation(Direction * (Speed * Body->GetBodyMass()), Location, Bone);
	}
}

void UKochHitReactionComponent::ClampBodySpeeds() const
{
	const double Max = RagdollSettleMaxSpeed + CarriedVelocity.Size();
	for (FBodyInstance* Body : Mesh->Bodies)
	{
		if (Body && Body->IsInstanceSimulatingPhysics())
		{
			const FVector Velocity = Body->GetUnrealWorldVelocity();
			if (Velocity.SizeSquared() > Max * Max)
			{
				Body->SetLinearVelocity(Velocity.GetSafeNormal() * Max, /*bAddToCurrent*/ false);
			}
		}
	}
}

void UKochHitReactionComponent::AddRagdollHit(const FKochDamageInfo& Info)
{
	if (!Mesh || SettleFrames <= 0 || Info.ShotDirection.IsNearlyZero() || PendingPushes.Num() >= PendingPushes.Max())
	{
		return;
	}
	const bool bOnHitBone = Mesh->GetBodyInstance(Info.BoneName) != nullptr;
	FPendingPush& Push = PendingPushes.AddDefaulted_GetRef();
	Push.Bone = bOnHitBone ? Info.BoneName : RagdollRootBone;
	Push.Location = bOnHitBone ? Info.HitLocation : Mesh->GetSocketLocation(RagdollRootBone);
	Push.Direction = Info.ShotDirection.GetSafeNormal();
	Push.Gore = Info.GetGoreScale();
	Push.bHead = Info.IsHeadshot();
}

void UKochHitReactionComponent::ApplyDeathPushes()
{
	// the whole body goes with the shot a little (all hits together, capped), each hit part more; speeds, so light parts are not thrown
	FVector BodyPush = FVector::ZeroVector;
	for (const FPendingPush& Push : PendingPushes)
	{
		BodyPush += Push.Direction * (DeathBodyPush * Push.Gore);
	}
	Mesh->SetAllPhysicsLinearVelocity(BodyPush.GetClampedToMaxSize(MaxDeathBodyPush), /*bAddToCurrent*/ true);
	for (const FPendingPush& Push : PendingPushes)
	{
		PushBody(Push.Bone, Push.Direction, FMath::Min(DeathHitPush * Push.Gore, MaxDeathHitPush) * (Push.bHead ? HitReactHeadPushScale : 1.0f), Push.Location);
	}
	PendingPushes.Reset();

	if (bBuckleKnees)
	{
		// dead weight: the pelvis drops, the knees go forward over the feet
		PushBody(RagdollRootBone, FVector::DownVector, DeathKneeBuckle, Mesh->GetSocketLocation(RagdollRootBone));
		const FVector Forward = GetOwner()->GetActorForwardVector();
		for (const FName& Knee : HitReactKnees)
		{
			if (Mesh->GetBoneIndex(Knee) != INDEX_NONE)
			{
				PushBody(Knee, Forward, DeathKneeBuckle, Mesh->GetSocketLocation(Knee));
			}
		}
	}
}

void UKochHitReactionComponent::DrivePhysicalAnimation(float DeltaTime, ELevelTick TickType)
{
	// Engine 5.8 issue (PhysicalAnimationComponent.cpp, comment in UpdateTargetActors): when physics blending starts mid-frame
	// (a hit or a death from inside a damage call), the mesh's animation tick may already have been deferred past physics.
	// Our prerequisite then puts us there too, while the mesh's end-physics blend has moved its component-space pose away.
	// UpdateTargetActors returns early in that case, but UpdatePhysicsEngineImp (creating the motors) indexes the empty pose
	// and asserts. So: no pose this frame, no update; the motors are created next frame, which runs in the normal order.
	if (PhysicalAnimation && !Mesh->GetEditableComponentSpaceTransforms().IsEmpty())
	{
		PhysicalAnimation->TickComponent(DeltaTime, TickType, nullptr);
	}
}

void UKochHitReactionComponent::CancelFlinch()
{
	if (State == EState::FlinchHold || State == EState::FlinchRecover)
	{
		EndFlinch();
		SetComponentTickEnabled(false);
	}
}

void UKochHitReactionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		FTimerManager& Timers = World->GetTimerManager();
		Timers.ClearTimer(BloodPoolTimer);
		Timers.ClearTimer(BodyFallTimer);
		Timers.ClearTimer(CoughTimer);
	}
	Super::EndPlay(EndPlayReason);
}

UAnimMontage* UKochHitReactionComponent::PickFlinch(EKochHitSide Side, bool bHeavy) const
{
	if (!Reactions)
	{
		return nullptr;
	}
	if (bHeavy && Reactions->FlinchHeavy.Num() > 0)
	{
		return PickRandomReaction(Reactions->FlinchHeavy);
	}

	const TArray<TObjectPtr<UAnimMontage>>* Pool = &Reactions->FlinchFront;
	switch (Side)
	{
	case EKochHitSide::Back: Pool = &Reactions->FlinchBack; break;
	case EKochHitSide::Left: Pool = &Reactions->FlinchLeft; break;
	case EKochHitSide::Right: Pool = &Reactions->FlinchRight; break;
	default: break;
	}
	return PickRandomReaction(Pool->Num() > 0 ? *Pool : Reactions->FlinchFront);
}

UAnimSequenceBase* UKochHitReactionComponent::PickDeath(EKochHitSide Side) const
{
	if (!Reactions)
	{
		return nullptr;
	}

	const TArray<TObjectPtr<UAnimSequenceBase>>* Pool = &Reactions->DeathFront;
	switch (Side)
	{
	case EKochHitSide::Back: Pool = &Reactions->DeathBack; break;
	case EKochHitSide::Left: Pool = &Reactions->DeathLeft; break;
	case EKochHitSide::Right: Pool = &Reactions->DeathRight; break;
	default: break;
	}
	return PickRandomReaction(Pool->Num() > 0 ? *Pool : Reactions->DeathFront);
}

FName UKochHitReactionComponent::FindFlinchRoot(EKochHitZone Zone, FName Bone) const
{
	if (Zone == EKochHitZone::Head)
	{
		return HitReactNeckBone;
	}
	if (Zone == EKochHitZone::Arm || Zone == EKochHitZone::Leg)
	{
		// only the hit limb swings: walk up to its upper arm or thigh
		const TCHAR* Root = Zone == EKochHitZone::Arm ? TEXT("upperarm_") : TEXT("thigh_");
		for (FName Current = Bone; !Current.IsNone(); Current = Mesh->GetParentBone(Current))
		{
			if (Current.ToString().StartsWith(Root))
			{
				return Current;
			}
		}
	}
	return FlinchRootBone;
}

void UKochHitReactionComponent::PlayWoundEffects(const FKochDamageInfo& Info) const
{
	if (!Reactions || !Reactions->BloodMist || Info.ShotDirection.IsNearlyZero())
	{
		return;
	}

	UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>();
	if (!Impacts)
	{
		return;
	}

	// the read that says "this went through someone": a puff leaving the far side along the shot, more for big rounds up close
	const float Gore = Info.GetGoreScale();
	const bool bMelee = Info.DamageType && Info.DamageType->IsChildOf(UKochMeleeDamageType::StaticClass());
	const FRotator Along = Info.ShotDirection.Rotation();
	FVector MistFrom = Info.HitLocation;

	// exit wound: where the shot line leaves the body (bullets only; a blade stays inside)
	if (!bMelee && bHasBodies && Gore >= 0.7f && Reactions->BloodEffects)
	{
		FHitResult Exit;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(KochExitWound), false);
		const FVector Beyond = Info.HitLocation + Info.ShotDirection * HitReactExitTraceLength;
		if (Mesh->LineTraceComponent(Exit, Beyond, Info.HitLocation + Info.ShotDirection, Params) && !Exit.bStartPenetrating)
		{
			Impacts->SpawnWound(*Reactions->BloodEffects, Mesh, Exit.BoneName, Exit.ImpactPoint, Exit.ImpactNormal, 1.4f * Gore);
			MistFrom = Exit.ImpactPoint;
		}
	}

	// what the player reads from across the street: a dark puff blown back out of the entry, droplet streaks leaving the exit
	if (const UKochGoreSubsystem* GoreFx = GetWorld()->GetSubsystem<UKochGoreSubsystem>(); GoreFx && GoreFx->IsReady())
	{
		Impacts->SpawnFX(GoreFx->BloodBurst, Info.HitLocation, (FVector::UpVector * 0.3 - Info.ShotDirection).Rotation());
		if (!bMelee)
		{
			Impacts->SpawnFX(GoreFx->BloodSpray, MistFrom, Along);
		}
		if (Info.IsHeadshot() || Gore >= 1.2f)
		{
			Impacts->SpawnFX(GoreFx->BloodSpray, MistFrom, FMath::VRandCone(Info.ShotDirection, FMath::DegreesToRadians(25.0f)).Rotation());
		}
	}

	const int32 Bursts = FMath::Clamp(FMath::RoundToInt32(Gore * 1.5f), 1, 3) + (Info.IsHeadshot() ? 1 : 0) - (bMelee ? 1 : 0);
	for (int32 Burst = 0; Burst < FMath::Max(Bursts, 1); ++Burst)
	{
		Impacts->SpawnFX(Reactions->BloodMist, MistFrom + Info.ShotDirection * (6.0f * Burst), Along);
	}
}

float UKochHitReactionComponent::GetStaggerTime(const FKochDamageInfo& Info) const
{
	float Time = TorsoStaggerTime;
	switch (Info.Zone)
	{
	case EKochHitZone::Arm: Time = ArmStaggerTime; break;
	case EKochHitZone::Leg: Time = LegStaggerTime; break;
	case EKochHitZone::None: Time = TorsoStaggerTime * 0.5f; break;
	default: break;
	}

	const bool bMelee = Info.DamageType && Info.DamageType->IsChildOf(UKochMeleeDamageType::StaticClass());
	return bMelee ? Time * 1.5f : Time;
}

void UKochHitReactionComponent::PlayHitReaction(const FKochDamageInfo& Info)
{
	if (!Mesh || State >= EState::Dying)
	{
		return;
	}

	const bool bMelee = Info.DamageType && Info.DamageType->IsChildOf(UKochMeleeDamageType::StaticClass());
	const EKochHitSide Side = FKochDamageInfo::GetHitSide(*GetOwner(), Info.ShotDirection);
	if (UAnimInstance* AnimInstance = Mesh->GetAnimInstance())
	{
		if (UAnimMontage* Flinch = PickFlinch(Side, Info.Zone == EKochHitZone::Leg || bMelee))
		{
			AnimInstance->Montage_Play(Flinch);
		}
	}

	if (!bHasBodies || Info.ShotDirection.IsNearlyZero())
	{
		return;
	}

	const FName Root = FindFlinchRoot(Info.Zone, Info.BoneName);
	if (State != EState::Idle && ActiveFlinchRoot != Root)
	{
		EndFlinch();
	}
	if (State == EState::Idle)
	{
		PhysicalAnimation->ApplyPhysicalAnimationSettingsBelow(Root, FlinchDrive, true);
		PhysicalAnimation->SetStrengthMultiplyer(1.0f);
		Mesh->SetAllBodiesBelowSimulatePhysics(Root, true, true);
		ActiveFlinchRoot = Root;
	}
	Mesh->SetAllBodiesBelowPhysicsBlendWeight(Root, 1.0f, false, true);

	// a hit below the simulated chain (pelvis, spine_01) still rocks it
	const bool bOnHitBone = Mesh->IsSimulatingPhysics(Info.BoneName);
	const FName PushedBone = bOnHitBone ? Info.BoneName : Root;
	// a leg is planted: it needs a harder kick to show where it was hit
	const float ZoneScale = Info.Zone == EKochHitZone::Head ? HitReactHeadPushScale : (Info.Zone == EKochHitZone::Leg ? HitReactLegPushScale : 1.0f);
	const float Push = FMath::Min(Info.Damage * FlinchPushPerDamage, MaxFlinchPush) * ZoneScale;
	PushBody(PushedBone, Info.ShotDirection, Push, bOnHitBone ? Info.HitLocation : Mesh->GetSocketLocation(PushedBone));

	State = EState::FlinchHold;
	StateTime = 0.0f;
	SetComponentTickEnabled(true);
}

void UKochHitReactionComponent::EndFlinch()
{
	if (!ActiveFlinchRoot.IsNone())
	{
		Mesh->SetAllBodiesBelowPhysicsBlendWeight(ActiveFlinchRoot, 0.0f, false, true);
		Mesh->SetAllBodiesBelowSimulatePhysics(ActiveFlinchRoot, false, true);
		ActiveFlinchRoot = NAME_None;
	}
	State = EState::Idle;
}

void UKochHitReactionComponent::StartDeath(const FKochDamageInfo& Info)
{
	if (!Mesh || (State >= EState::Dying && State != EState::Downed))
	{
		return;
	}

	UWorld* World = GetWorld();
	FTimerManager& Timers = World->GetTimerManager();
	Timers.ClearTimer(CoughTimer);

	const bool bWasDowned = State == EState::Downed;
	State = EState::Dying;
	StateTime = 0.0f;
	ActiveFlinchRoot = NAME_None;

	if (!bHasBodies)
	{
		// nothing to simulate: the owner animates its own death
		State = EState::Dead;
		return;
	}

	const bool bTakedown = Info.DamageType && Info.DamageType->IsChildOf(UKochTakedownDamageType::StaticClass());
	// a man already down has no tone to fade: finishing him is always instant
	const bool bInstant = bWasDowned;
	// a headshot switches him off: no hold, the death pose only shapes the first instant of the fold (a body with no tone at
	// all stood on its straight legs for most of a second)
	const bool bSwitchedOff = Info.IsHeadshot() && !bTakedown;
	HoldTime = bTakedown ? TakedownHoldTime : (bSwitchedOff ? 0.0f : DeathHoldTime);
	LimpTime = bTakedown ? TakedownLimpTime : (bSwitchedOff ? HeadshotLimpTime : DeathLimpTime);
	StartTone = 1.0f;
	EndTone = 0.0f;
	BeginRagdoll(Info, bInstant, bTakedown);

	if (bInstant)
	{
		State = EState::Dead;
	}
	else
	{
		SetComponentTickEnabled(true);
	}

	if (Reactions && Reactions->BloodEffects)
	{
		Timers.SetTimer(BloodPoolTimer, this, &UKochHitReactionComponent::SpawnBloodPool, BloodPoolDelay, false);
	}
	if (!bWasDowned)
	{
		Timers.SetTimer(BodyFallTimer, this, &UKochHitReactionComponent::PlayBodyFall, bInstant ? 0.45f : HoldTime + LimpTime + 0.2f, false);
	}
	if (UKochCorpseSubsystem* Corpses = World->GetSubsystem<UKochCorpseSubsystem>())
	{
		if (bWasDowned)
		{
			Corpses->SetDying(GetOwner(), false);
		}
		else
		{
			Corpses->AddCorpse(GetOwner(), Mesh);
		}
	}
}

void UKochHitReactionComponent::StartDyingFall(const FKochDamageInfo& Info)
{
	if (!Mesh || !bHasBodies || State >= EState::Dying)
	{
		return;
	}

	UWorld* World = GetWorld();
	World->GetTimerManager().ClearTimer(CoughTimer);
	State = EState::Dying;
	StateTime = 0.0f;
	ActiveFlinchRoot = NAME_None;
	HoldTime = DeathHoldTime;
	LimpTime = DyingFallTime;
	StartTone = 1.0f;
	EndTone = DyingTone;
	BeginRagdoll(Info, false, false);
	SetComponentTickEnabled(true);

	{
		World->GetTimerManager().SetTimer(BodyFallTimer, this, &UKochHitReactionComponent::PlayBodyFall, HoldTime + LimpTime, false);
	}
	if (UKochCorpseSubsystem* Corpses = World->GetSubsystem<UKochCorpseSubsystem>())
	{
		Corpses->AddCorpse(GetOwner(), Mesh, true);
	}
}

void UKochHitReactionComponent::GoLimp(float FadeTime)
{
	if (!Mesh || !bHasBodies || (State != EState::Downed && State != EState::Dying))
	{
		return;
	}

	StartTone = State == EState::Downed ? EndTone : FMath::Max(EndTone, 0.0f);
	EndTone = 0.0f;
	LimpTime = FMath::Max(FadeTime, 0.05f);
	State = EState::Limping;
	StateTime = 0.0f;
	SetComponentTickEnabled(true);

	if (Reactions && Reactions->BloodEffects)
	{
		GetWorld()->GetTimerManager().SetTimer(BloodPoolTimer, this, &UKochHitReactionComponent::SpawnBloodPool, LimpTime + 0.5f, false);
	}
	if (UKochCorpseSubsystem* Corpses = GetWorld()->GetSubsystem<UKochCorpseSubsystem>())
	{
		Corpses->SetDying(GetOwner(), false);
	}
}

bool UKochHitReactionComponent::PlaySurrenderPose() const
{
	if (!Mesh || !Reactions || !Reactions->SurrenderLoop)
	{
		return false;
	}
	Mesh->PlayAnimation(Reactions->SurrenderLoop, true);
	return true;
}

void UKochHitReactionComponent::BeginRagdoll(const FKochDamageInfo& Info, bool bInstant, bool bTakedown)
{
	PoolBone = Info.IsHeadshot() ? HitReactHeadBone : HitReactChestBone;
	if (Mesh->GetBoneIndex(PoolBone) == INDEX_NONE)
	{
		PoolBone = RagdollRootBone;
	}

	// the death clip is only the motor target: the visible pose is always the simulated one, so the switch does not pop
	if (!bInstant)
	{
		if (UAnimSequenceBase* Clip = PickDeath(FKochDamageInfo::GetHitSide(*GetOwner(), Info.ShotDirection)))
		{
			Mesh->PlayAnimation(Clip, false);
		}
	}

	Mesh->SetCollisionProfileName(RagdollCollisionProfile);
	Mesh->SetCollisionResponseToChannel(Koch::BulletChannel, ECR_Block); // corpses still take bullets (and bleed)
	if (bInstant)
	{
		// a headshot switches the body off: no muscle tone at all
		PhysicalAnimation->SetStrengthMultiplyer(0.0f);
		Mesh->bPauseAnims = true;
	}
	else
	{
		PhysicalAnimation->ApplyPhysicalAnimationSettingsBelow(RagdollRootBone, DeathDrive, true);
		PhysicalAnimation->SetStrengthMultiplyer(1.0f);
	}
	PrepareRagdoll();
	Mesh->SetSimulatePhysics(true);
	Mesh->SetPhysicsBlendWeight(1.0f);
	Mesh->WakeAllRigidBodies();
	// the body goes on with what the man was doing, not with what its kinematic bodies picked up from the animation
	Mesh->SetAllPhysicsLinearVelocity(CarriedVelocity, /*bAddToCurrent*/ false);
	Mesh->SetAllPhysicsAngularVelocityInDegrees(FVector::ZeroVector, /*bAddToCurrent*/ false);
	SettleFrames = HitReactSettleFrames;
	SettleTimeLeft = RagdollSettleTime;
	SetComponentTickEnabled(true);
	// the pushes wait for the joints to settle (ApplyDeathPushes), else the snap-back burst carries them off in random directions
	PendingPushes.Reset();
	bBuckleKnees = !bTakedown;
	if (!bTakedown)
	{
		AddRagdollHit(Info);
	}
}

void UKochHitReactionComponent::StartBlindReaction()
{
	if (!Mesh || State >= EState::Dying)
	{
		return;
	}

	if (UAnimInstance* AnimInstance = Mesh->GetAnimInstance())
	{
		if (UAnimMontage* Flinch = PickFlinch(EKochHitSide::Front, true))
		{
			AnimInstance->Montage_Play(Flinch);
		}
	}

	if (Reactions && Reactions->CoughSounds.Num() > 0)
	{
		GetWorld()->GetTimerManager().SetTimer(CoughTimer, this, &UKochHitReactionComponent::Cough, 0.35f, false);
	}
}

void UKochHitReactionComponent::StopBlindReaction()
{
	GetWorld()->GetTimerManager().ClearTimer(CoughTimer);
}

void UKochHitReactionComponent::Cough()
{
	if (!Reactions || State >= EState::Dying)
	{
		return;
	}

	const FVector Mouth = Mesh->GetBoneIndex(HitReactHeadBone) != INDEX_NONE ? Mesh->GetSocketLocation(HitReactHeadBone) : GetOwner()->GetActorLocation();
	if (USoundBase* Sound = PickRandomReaction(Reactions->CoughSounds))
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Mouth);
	}

	// every cough shakes the body
	if (UAnimInstance* AnimInstance = Mesh->GetAnimInstance())
	{
		if (UAnimMontage* Flinch = PickFlinch(FMath::RandBool() ? EKochHitSide::Front : EKochHitSide::Back, false))
		{
			AnimInstance->Montage_Play(Flinch, 0.8f);
		}
	}

	GetWorld()->GetTimerManager().SetTimer(CoughTimer, this, &UKochHitReactionComponent::Cough,
		FMath::FRandRange(Reactions->CoughInterval.X, Reactions->CoughInterval.Y), false);
}

void UKochHitReactionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (SettleFrames > 0)
	{
		Mesh->SetAllPhysicsLinearVelocity(CarriedVelocity, /*bAddToCurrent*/ false);
		Mesh->SetAllPhysicsAngularVelocityInDegrees(FVector::ZeroVector, /*bAddToCurrent*/ false);
		if (--SettleFrames == 0)
		{
			ApplyDeathPushes();
		}
	}
	else if (SettleTimeLeft > 0.0f)
	{
		ClampBodySpeeds();
		SettleTimeLeft -= DeltaTime;
	}

	if (State != EState::Idle && State != EState::Dead)
	{
		DrivePhysicalAnimation(DeltaTime, TickType);
	}

	StateTime += DeltaTime;

	switch (State)
	{
	case EState::FlinchHold:
		if (StateTime >= FlinchHoldTime)
		{
			State = EState::FlinchRecover;
			StateTime = 0.0f;
		}
		break;

	case EState::FlinchRecover:
	{
		const float Alpha = FMath::Clamp(StateTime / FlinchRecoverTime, 0.0f, 1.0f);
		Mesh->SetAllBodiesBelowPhysicsBlendWeight(ActiveFlinchRoot, 1.0f - Alpha, false, true);
		if (Alpha >= 1.0f)
		{
			EndFlinch();
			SetComponentTickEnabled(false);
		}
		break;
	}

	case EState::Dying:
	case EState::Limping:
	{
		const float Alpha = FMath::Clamp((StateTime - (State == EState::Dying ? HoldTime : 0.0f)) / LimpTime, 0.0f, 1.0f);
		PhysicalAnimation->SetStrengthMultiplyer(FMath::Lerp(StartTone, EndTone, Alpha));
		if (Alpha >= 1.0f)
		{
			if (EndTone > 0.0f)
			{
				// down but alive: the motors hold a weak pose (they keep following the pose, so the tick stays on);
				// a writhing loop takes over the target when the set has one
				State = EState::Downed;
				if (Reactions && Reactions->DyingLoop)
				{
					Mesh->PlayAnimation(Reactions->DyingLoop, true);
				}
			}
			else
			{
				// plain ragdoll from here: the animation has nothing left to add
				Mesh->bPauseAnims = true;
				State = EState::Dead;
				SetComponentTickEnabled(false);
			}
		}
		break;
	}

	case EState::Downed:
		break;

	default:
		if (SettleTimeLeft <= 0.0f)
		{
			SetComponentTickEnabled(false);
		}
		break;
	}
}

void UKochHitReactionComponent::SpawnBloodPool()
{
	if (!Mesh || !Reactions || !Reactions->BloodEffects)
	{
		return;
	}

	if (UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>())
	{
		Impacts->SpawnBloodPool(*Reactions->BloodEffects, Mesh->GetSocketLocation(PoolBone), GetOwner());
	}
}

void UKochHitReactionComponent::PlayBodyFall()
{
	if (!Mesh)
	{
		return;
	}
	const FVector Floor = Mesh->GetSocketLocation(RagdollRootBone);
	if (Reactions && Reactions->BodyFallSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Reactions->BodyFallSound, Floor);
	}
	// the weight of a man and his gear on the floor
	if (const UKochKillFeelSubsystem* KillFeel = GetWorld()->GetSubsystem<UKochKillFeelSubsystem>())
	{
		KillFeel->PlayBodyFall(Floor);
	}
}

// ---------------------------------------------------------------- corpses

bool UKochCorpseSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochCorpseSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CheckTimer);
	}
	Super::Deinitialize();
}

void UKochCorpseSubsystem::EnsureTimer()
{
	if (!CheckTimer.IsValid())
	{
		GetWorld()->GetTimerManager().SetTimer(CheckTimer, this, &UKochCorpseSubsystem::CheckCorpses, CheckInterval, true);
	}
}

void UKochCorpseSubsystem::SetDying(const AActor* Corpse, bool bDying)
{
	for (FCorpse& Entry : Corpses)
	{
		if (Entry.Actor.Get() == Corpse)
		{
			Entry.bDying = bDying;
			Entry.SettleStart = GetWorld()->GetTimeSeconds();
			Entry.SlowChecks = 0;
		}
	}
}

bool UKochCorpseSubsystem::CanStartDying() const
{
	int32 Dying = 0;
	for (const FCorpse& Entry : Corpses)
	{
		Dying += (Entry.bDying && Entry.Actor.IsValid()) ? 1 : 0;
	}
	return Dying < MaxDying;
}

void UKochCorpseSubsystem::GetStats(int32& OutSimulating, int32& OutFrozen, int32& OutDying) const
{
	OutSimulating = OutFrozen = OutDying = 0;
	for (const FCorpse& Entry : Corpses)
	{
		if (!Entry.Actor.IsValid())
		{
			continue;
		}
		OutDying += Entry.bDying ? 1 : 0;
		OutFrozen += Entry.bFrozen ? 1 : 0;
		OutSimulating += (!Entry.bFrozen && !Entry.bDying) ? 1 : 0;
	}
}

void UKochCorpseSubsystem::AddCorpse(AActor* Corpse, USkeletalMeshComponent* Body, bool bDying)
{
	if (!Corpse || !Body)
	{
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	Corpses.RemoveAll([](const FCorpse& Entry) { return !Entry.Actor.IsValid() || !Entry.Body.IsValid(); });

	FCorpse& Added = Corpses.AddDefaulted_GetRef();
	Added.Actor = Corpse;
	Added.Body = Body;
	Added.SettleStart = Now;
	Added.bDying = bDying;

	// too many simulating: freeze the oldest that has had time to fall (never one still in the air)
	int32 Active = 0;
	for (const FCorpse& Entry : Corpses)
	{
		Active += (Entry.bFrozen || Entry.bDying) ? 0 : 1;
	}
	for (int32 Index = 0; Active > MaxActiveRagdolls && Index < Corpses.Num() - 1; ++Index)
	{
		if (!Corpses[Index].bFrozen && !Corpses[Index].bDying && Now - Corpses[Index].SettleStart >= MinSimulateTime)
		{
			Freeze(Corpses[Index]);
			--Active;
		}
	}

	// too many bodies: remove the oldest one nobody is looking at (else the oldest); never a man still dying
	while (Corpses.Num() > FMath::Max(1, CVarKochMaxCorpses.GetValueOnGameThread()))
	{
		int32 Victim = Corpses.IndexOfByPredicate([](const FCorpse& Entry) { return !Entry.bDying; });
		if (Victim == INDEX_NONE)
		{
			break;
		}
		for (int32 Index = Victim; Index < Corpses.Num() / 2; ++Index)
		{
			if (!Corpses[Index].bDying && !Corpses[Index].Actor->WasRecentlyRendered(0.5f))
			{
				Victim = Index;
				break;
			}
		}
		Corpses[Victim].Actor->Destroy();
		Corpses.RemoveAt(Victim);
	}

	EnsureTimer();
}

void UKochCorpseSubsystem::WakeCorpse(AActor* Corpse)
{
	for (FCorpse& Entry : Corpses)
	{
		if (Entry.Actor.Get() == Corpse)
		{
			if (Entry.bFrozen)
			{
				Unfreeze(Entry);
			}
			return;
		}
	}
}

void UKochCorpseSubsystem::CheckCorpses()
{
	const double Now = GetWorld()->GetTimeSeconds();
	for (int32 Index = Corpses.Num() - 1; Index >= 0; --Index)
	{
		FCorpse& Entry = Corpses[Index];
		USkeletalMeshComponent* Body = Entry.Body.Get();
		if (!Entry.Actor.IsValid() || !Body)
		{
			Corpses.RemoveAt(Index);
			continue;
		}

		if (Entry.bFrozen || Entry.bDying || Now - Entry.SettleStart < MinSimulateTime)
		{
			continue;
		}

		Entry.SlowChecks = Body->GetPhysicsLinearVelocity().Size() < SettleSpeed ? Entry.SlowChecks + 1 : 0;
		if (Entry.SlowChecks >= SettleChecks || Now - Entry.SettleStart > MaxSimulateTime)
		{
			Freeze(Entry);
		}
	}

	if (Corpses.IsEmpty())
	{
		GetWorld()->GetTimerManager().ClearTimer(CheckTimer);
	}
}

void UKochCorpseSubsystem::Freeze(FCorpse& Corpse)
{
	USkeletalMeshComponent* Body = Corpse.Body.Get();
	AActor* Actor = Corpse.Actor.Get();
	if (!Body || !Actor)
	{
		return;
	}

	// Not simulating: no solver cost, and the next body falling on it does not wake the whole heap (a shot does, WakeCorpse).
	// Ticks off: no bone update or skinning refresh; the last pose stays on screen. The body alone casts the shadow.
	Body->SetAllBodiesSimulatePhysics(false);
	TInlineComponentArray<UMeshComponent*> Parts(Actor);   // face, outfit and hair too
	for (UMeshComponent* Part : Parts)
	{
		Part->SetComponentTickEnabled(false);
		if (USkeletalMeshComponent* Skinned = Cast<USkeletalMeshComponent>(Part))
		{
			Skinned->bNoSkeletonUpdate = true;
		}
		if (Part != Body && Part->CastShadow)
		{
			Part->SetCastShadow(false);
		}
	}
	Corpse.bFrozen = true;
}

void UKochCorpseSubsystem::Unfreeze(FCorpse& Corpse)
{
	USkeletalMeshComponent* Body = Corpse.Body.Get();
	AActor* Actor = Corpse.Actor.Get();
	if (!Body || !Actor)
	{
		return;
	}

	TInlineComponentArray<UMeshComponent*> Parts(Actor);
	for (UMeshComponent* Part : Parts)
	{
		Part->SetComponentTickEnabled(true);
		if (USkeletalMeshComponent* Skinned = Cast<USkeletalMeshComponent>(Part))
		{
			Skinned->bNoSkeletonUpdate = false;
		}
	}
	Body->SetAllBodiesSimulatePhysics(true);
	Body->WakeAllRigidBodies();
	Corpse.bFrozen = false;
	Corpse.SlowChecks = 0;
	Corpse.SettleStart = GetWorld()->GetTimeSeconds() - MinSimulateTime * 0.5;
	EnsureTimer();
}
