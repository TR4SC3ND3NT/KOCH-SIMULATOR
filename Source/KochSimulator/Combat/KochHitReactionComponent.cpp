// See KochHitReactionComponent.h.

#include "Combat/KochHitReactionComponent.h"
#include "Combat/KochDamageTypes.h"
#include "Combat/KochImpactEffects.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
	template <typename T>
	T* PickRandomReaction(const TArray<TObjectPtr<T>>& Pool)
	{
		return Pool.Num() > 0 ? Pool[FMath::RandHelper(Pool.Num())].Get() : nullptr;
	}

	/** Mass-independent feel: head bodies are light, so a head push is scaled down to avoid a whiplash snap. */
	constexpr float HitReactHeadImpulseScale = 0.35f;

	const FName HitReactChestBone("spine_02");
	const FName HitReactHeadBone("head");
	const FName HitReactNeckBone("neck_01");
}

UKochHitReactionComponent::UKochHitReactionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	ReactionSet = TSoftObjectPtr<UKochHitReactionSet>(FSoftObjectPath(TEXT("/Game/KochSimulator/Combat/DA_KochHitReactions.DA_KochHitReactions")));

	// world-space targets: the simulated bodies chase the animated pose. Strengths from Epic's physical animation docs.
	FlinchDrive.bIsLocalSimulation = false;
	FlinchDrive.OrientationStrength = 1000.0f;
	FlinchDrive.AngularVelocityStrength = 100.0f;
	FlinchDrive.PositionStrength = 1000.0f;
	FlinchDrive.VelocityStrength = 100.0f;

	DeathDrive.bIsLocalSimulation = false;
	DeathDrive.OrientationStrength = 500.0f;
	DeathDrive.AngularVelocityStrength = 50.0f;
	DeathDrive.PositionStrength = 500.0f;
	DeathDrive.VelocityStrength = 50.0f;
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

	PhysicalAnimation = NewObject<UPhysicalAnimationComponent>(GetOwner(), TEXT("KochPhysicalAnimation"));
	PhysicalAnimation->RegisterComponent();
	PhysicalAnimation->SetSkeletalMeshComponent(Mesh);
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
	if (Zone == EKochHitZone::Arm)
	{
		// only the hit arm swings: walk up to its upper arm
		for (FName Current = Bone; !Current.IsNone(); Current = Mesh->GetParentBone(Current))
		{
			if (Current.ToString().StartsWith(TEXT("upperarm_")))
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

	if (UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>())
	{
		// the read that says "this went through someone": a puff leaving the far side along the shot
		const FRotator Along = Info.ShotDirection.Rotation();
		Impacts->SpawnFX(Reactions->BloodMist, Info.HitLocation, Along);
		if (Info.IsHeadshot())
		{
			Impacts->SpawnFX(Reactions->BloodMist, Info.HitLocation + Info.ShotDirection * 8.0f, Along);
		}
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

	if (!bHasBodies || Info.Zone == EKochHitZone::Leg || Info.ShotDirection.IsNearlyZero())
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
	const FName ImpulseBone = Mesh->IsSimulatingPhysics(Info.BoneName) ? Info.BoneName : Root;
	const float Impulse = FMath::Min(Info.Damage * FlinchImpulsePerDamage, MaxFlinchImpulse) * (Info.Zone == EKochHitZone::Head ? HitReactHeadImpulseScale : 1.0f);
	Mesh->AddImpulseAtLocation(Info.ShotDirection * Impulse, Info.HitLocation, ImpulseBone);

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
	if (!Mesh || State >= EState::Dying)
	{
		return;
	}

	UWorld* World = GetWorld();
	FTimerManager& Timers = World->GetTimerManager();
	Timers.ClearTimer(CoughTimer);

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
	const bool bInstant = Info.IsHeadshot() && !bTakedown;
	HoldTime = bTakedown ? TakedownHoldTime : DeathHoldTime;
	LimpTime = bTakedown ? TakedownLimpTime : DeathLimpTime;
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
	Mesh->SetSimulatePhysics(true);
	Mesh->SetPhysicsBlendWeight(1.0f);
	Mesh->WakeAllRigidBodies();

	if (!bTakedown && !Info.ShotDirection.IsNearlyZero())
	{
		const FName ImpulseBone = Mesh->IsSimulatingPhysics(Info.BoneName) ? Info.BoneName : RagdollRootBone;
		const float Impulse = FMath::Min(Info.Damage * DeathImpulsePerDamage, MaxDeathImpulse) * (Info.IsHeadshot() ? HitReactHeadImpulseScale : 1.0f);
		Mesh->AddImpulseAtLocation(Info.ShotDirection * Impulse, Info.HitLocation, ImpulseBone);
	}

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
	if (Reactions && Reactions->BodyFallSound)
	{
		Timers.SetTimer(BodyFallTimer, this, &UKochHitReactionComponent::PlayBodyFall, bInstant ? 0.45f : HoldTime + LimpTime + 0.2f, false);
	}
	if (UKochCorpseSubsystem* Corpses = World->GetSubsystem<UKochCorpseSubsystem>())
	{
		Corpses->AddCorpse(GetOwner(), Mesh);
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
	{
		const float Alpha = FMath::Clamp((StateTime - HoldTime) / LimpTime, 0.0f, 1.0f);
		PhysicalAnimation->SetStrengthMultiplyer(1.0f - Alpha);
		if (Alpha >= 1.0f)
		{
			// plain ragdoll from here: the animation has nothing left to add
			Mesh->bPauseAnims = true;
			State = EState::Dead;
			SetComponentTickEnabled(false);
		}
		break;
	}

	default:
		SetComponentTickEnabled(false);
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
	if (Mesh && Reactions && Reactions->BodyFallSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Reactions->BodyFallSound, Mesh->GetSocketLocation(RagdollRootBone));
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

void UKochCorpseSubsystem::AddCorpse(AActor* Corpse, USkeletalMeshComponent* Body)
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

	// too many simulating: freeze the oldest that has had time to fall (never one still in the air)
	int32 Active = 0;
	for (const FCorpse& Entry : Corpses)
	{
		Active += Entry.bFrozen ? 0 : 1;
	}
	for (int32 Index = 0; Active > MaxActiveRagdolls && Index < Corpses.Num() - 1; ++Index)
	{
		if (!Corpses[Index].bFrozen && Now - Corpses[Index].SettleStart >= MinSimulateTime)
		{
			Freeze(Corpses[Index]);
			--Active;
		}
	}

	// too many bodies: remove the oldest one nobody is looking at (else the oldest)
	while (Corpses.Num() > MaxCorpses)
	{
		int32 Victim = 0;
		for (int32 Index = 0; Index < Corpses.Num() / 2; ++Index)
		{
			if (!Corpses[Index].Actor->WasRecentlyRendered(0.5f))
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

		if (Entry.bFrozen)
		{
			// something (a falling body, an explosion) woke it: show the motion again
			if (Body->RigidBodyIsAwake())
			{
				Unfreeze(Entry);
			}
			continue;
		}

		if (Now - Entry.SettleStart < MinSimulateTime)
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

	// asleep: no solver cost. Tick off: no bone update or skinning refresh; the last pose stays on screen.
	Body->PutAllRigidBodiesToSleep();
	TInlineComponentArray<USkeletalMeshComponent*> Meshes(Actor);
	for (USkeletalMeshComponent* Part : Meshes)
	{
		Part->SetComponentTickEnabled(false);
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

	TInlineComponentArray<USkeletalMeshComponent*> Meshes(Actor);
	for (USkeletalMeshComponent* Part : Meshes)
	{
		Part->SetComponentTickEnabled(true);
	}
	Body->WakeAllRigidBodies();
	Corpse.bFrozen = false;
	Corpse.SlowChecks = 0;
	Corpse.SettleStart = GetWorld()->GetTimeSeconds() - MinSimulateTime * 0.5;
	EnsureTimer();
}
