// See KochKnife.h.

#include "Combat/KochKnife.h"
#include "AI/KochAwarenessComponent.h"
#include "AI/KochEnemyCharacter.h"
#include "Combat/KochDamageTypes.h"
#include "Combat/KochImpactEffects.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Player/KochHurtFeedbackComponent.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "Variant_Shooter/AI/ShooterNPC.h"

namespace
{
	/** One procedural key of the view model: offset from rest (cm) and rotation (degrees). */
	struct FKnifeKey
	{
		float Time;
		FVector Location;
		FRotator Rotation;
	};

	// stab: pull back, punch forward and a little inward; slash: cock right, sweep left across the body
	const FKnifeKey KnifeStabWindup{0.0f, FVector(-7.0, 3.0, -3.0), FRotator(8.0, 4.0, 0.0)};
	const FKnifeKey KnifeStabHit{0.0f, FVector(33.0, -8.0, 4.0), FRotator(-6.0, -5.0, 0.0)};
	const FKnifeKey KnifeSlashWindup{0.0f, FVector(-4.0, 12.0, 7.0), FRotator(12.0, 38.0, 45.0)};
	const FKnifeKey KnifeSlashHit{0.0f, FVector(20.0, -26.0, -5.0), FRotator(-12.0, -48.0, -35.0)};

	/** Takedown: raise, stab, pull out, stab again, lower (times in s). */
	const FKnifeKey KnifeTakedownKeys[] = {
		{0.00f, FVector(0.0, 0.0, 0.0), FRotator(0.0, 0.0, 0.0)},
		{0.22f, FVector(-10.0, 6.0, 9.0), FRotator(32.0, 6.0, -25.0)},
		{0.30f, FVector(30.0, -5.0, -3.0), FRotator(-22.0, -5.0, 0.0)},
		{0.46f, FVector(6.0, 0.0, 5.0), FRotator(12.0, 0.0, -10.0)},
		{0.58f, FVector(31.0, -6.0, -4.0), FRotator(-24.0, -6.0, 0.0)},
		{0.82f, FVector(10.0, 0.0, 0.0), FRotator(6.0, 0.0, 0.0)},
		{1.15f, FVector(0.0, 0.0, 0.0), FRotator(0.0, 0.0, 0.0)},
	};
	constexpr float KnifeTakedownFirstStab = 0.28f;
	constexpr float KnifeTakedownSecondStab = 0.56f;

	/** Damage of the takedown stab: kills any normal enemy outright (torso zone, so it is not a "headshot"). */
	constexpr float KnifeTakedownDamage = 1000.0f;

	FVector LerpKnifeLocation(const FVector& A, const FVector& B, float Alpha) { return A + (B - A) * Alpha; }
	FRotator LerpKnifeRotation(const FRotator& A, const FRotator& B, float Alpha) { return A + (B - A) * Alpha; }
}

AKochKnife::AKochKnife()
{
	ItemSlot = EKochItemSlot::Melee;
	EquipTime = 0.3f;
	// blade forward, edge down, tipped a little up and inward
	RestOffset = FTransform(FRotator(8.0, -10.0, -15.0), FVector(30.0, 14.0, -15.0));
}

void AKochKnife::StartPrimaryUse()
{
	if (!IsEquipped() || Phase == EPhase::Takedown)
	{
		return;
	}
	if (Phase != EPhase::Idle)
	{
		// combo: the next swing starts as soon as this one may be cancelled
		bQueued = true;
		return;
	}
	if (!TryTakedown())
	{
		StartAttack();
	}
}

void AKochKnife::OnUnequipped()
{
	if (Phase == EPhase::Takedown)
	{
		EndTakedown();
	}
	EndHitStop();
	Phase = EPhase::Idle;
	bQueued = false;
	Super::OnUnequipped();
}

void AKochKnife::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Phase == EPhase::Takedown)
	{
		EndTakedown();
	}
	EndHitStop();
	GetWorldTimerManager().ClearTimer(HitStopTimer);
	Super::EndPlay(EndPlayReason);
}

void AKochKnife::StartAttack()
{
	Phase = EPhase::Windup;
	PhaseTime = 0.0f;
	bQueued = false;
}

void AKochKnife::UpdatePose(float DeltaSeconds)
{
	PhaseTime += DeltaSeconds;

	const FKnifeKey& Windup = bSlash ? KnifeSlashWindup : KnifeStabWindup;
	const FKnifeKey& Hit = bSlash ? KnifeSlashHit : KnifeStabHit;

	switch (Phase)
	{
	case EPhase::Windup:
	{
		const float Alpha = FMath::Clamp(PhaseTime / WindupTime, 0.0f, 1.0f);
		PoseLocation = LerpKnifeLocation(FVector::ZeroVector, Windup.Location, FMath::Sin(Alpha * UE_HALF_PI));
		PoseRotation = LerpKnifeRotation(FRotator::ZeroRotator, Windup.Rotation, FMath::Sin(Alpha * UE_HALF_PI));
		if (Alpha >= 1.0f)
		{
			Phase = EPhase::Strike;
			PhaseTime = 0.0f;
			Strike();
		}
		break;
	}

	case EPhase::Strike:
	{
		// fast out, the blade snaps to full reach
		const float Alpha = FMath::Clamp(PhaseTime / StrikeTime, 0.0f, 1.0f);
		const float Ease = 1.0f - FMath::Square(1.0f - Alpha);
		PoseLocation = LerpKnifeLocation(Windup.Location, Hit.Location, Ease);
		PoseRotation = LerpKnifeRotation(Windup.Rotation, Hit.Rotation, Ease);
		if (Alpha >= 1.0f)
		{
			Phase = EPhase::Recover;
			PhaseTime = 0.0f;
		}
		break;
	}

	case EPhase::Recover:
	{
		const float Alpha = FMath::Clamp(PhaseTime / RecoverTime, 0.0f, 1.0f);
		const float Ease = FMath::SmoothStep(0.0f, 1.0f, Alpha);
		PoseLocation = LerpKnifeLocation(Hit.Location, FVector::ZeroVector, Ease);
		PoseRotation = LerpKnifeRotation(Hit.Rotation, FRotator::ZeroRotator, Ease);
		if (bQueued && Alpha >= 0.35f)
		{
			bSlash = !bSlash;
			StartAttack();
		}
		else if (Alpha >= 1.0f)
		{
			bSlash = !bSlash;
			Phase = EPhase::Idle;
		}
		break;
	}

	case EPhase::Takedown:
		UpdateTakedown(DeltaSeconds);
		break;

	default:
		PoseLocation = FVector::ZeroVector;
		PoseRotation = FRotator::ZeroRotator;
		break;
	}
}

void AKochKnife::Strike()
{
	FVector Eye;
	FRotator View;
	GetHolderView(Eye, View);
	const FVector Direction = View.Vector();

	if (SwingSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, SwingSound, Eye + Direction * 40.0f);
	}

	// bullet channel: reaches the physics-asset bodies (hit zones) through enemy capsules, and stops at walls
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochKnife), false, Holder.Get());
	Params.AddIgnoredActor(this);
	FHitResult Hit;
	if (!GetWorld()->SweepSingleByChannel(Hit, Eye, Eye + Direction * Reach, FQuat::Identity, Koch::BulletChannel, FCollisionShape::MakeSphere(SweepRadius), Params))
	{
		return;
	}

	if (Cast<APawn>(Hit.GetActor()))
	{
		HitBody(Hit, Direction, bSlash ? SlashDamage : StabDamage, UKochMeleeDamageType::StaticClass());
		return;
	}

	// steel on a wall: a clink and a small jolt, no decal (it is not a bullet hole)
	if (WallSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, WallSound, Hit.ImpactPoint);
	}
	if (UKochHurtFeedbackComponent* Feedback = UKochHurtFeedbackComponent::FindOrAdd(Holder.Get()))
	{
		Feedback->AddViewPunch(WallPunch);
	}
	StartHitStop(nullptr);
}

void AKochKnife::HitBody(const FHitResult& Hit, const FVector& Direction, float Damage, TSubclassOf<UDamageType> DamageType)
{
	AActor* Victim = Hit.GetActor();
	if (!Victim)
	{
		return;
	}

	if (ImpactEffects)
	{
		if (UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>())
		{
			Impacts->PlayImpact(*ImpactEffects, Hit, Direction, EKochSurface::Flesh);
		}
	}
	if (FleshSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, FleshSound, Hit.ImpactPoint);
	}

	// effects first: the damage may kill and ragdoll the body
	const ACharacter* Character = Holder.Get();
	UGameplayStatics::ApplyPointDamage(Victim, Damage, Direction, Hit, Character ? Character->GetController() : nullptr, this, DamageType);

	if (UKochHurtFeedbackComponent* Feedback = UKochHurtFeedbackComponent::FindOrAdd(Holder.Get()))
	{
		// a slash drags the view the way the blade went
		Feedback->AddViewPunch(bSlash && Phase != EPhase::Takedown ? FRotator(FleshPunch.Pitch * 0.6f, -FleshPunch.Yaw * 1.5f, 0.0f) : FleshPunch);
	}
	StartHitStop(Victim);
}

void AKochKnife::StartHitStop(AActor* Victim)
{
	if (HitStopTime <= 0.0f)
	{
		return;
	}

	EndHitStop();

	// per-actor freeze (not global time dilation): only the two bodies and the blade stop, the world keeps running
	if (ACharacter* Character = Holder.Get())
	{
		Character->CustomTimeDilation = HitStopDilation;
	}
	if (Victim)
	{
		Victim->CustomTimeDilation = HitStopDilation;
	}
	CustomTimeDilation = HitStopDilation;
	HitStopVictim = Victim;

	GetWorldTimerManager().SetTimer(HitStopTimer, this, &AKochKnife::EndHitStop, HitStopTime, false);
}

void AKochKnife::EndHitStop()
{
	if (ACharacter* Character = Holder.Get())
	{
		Character->CustomTimeDilation = 1.0f;
	}
	if (AActor* Victim = HitStopVictim.Get())
	{
		Victim->CustomTimeDilation = 1.0f;
	}
	HitStopVictim = nullptr;
	CustomTimeDilation = 1.0f;
}

bool AKochKnife::TryTakedown()
{
	ACharacter* Character = Holder.Get();
	APlayerController* Controller = GetHolderPlayerController();
	if (!Character || !Controller)
	{
		return false;
	}

	FVector Eye;
	FRotator View;
	GetHolderView(Eye, View);

	// capsules: the whole body counts, not just the bone the crosshair is on
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochTakedown), false, Character);
	Params.AddIgnoredActor(this);
	FHitResult Hit;
	if (!GetWorld()->SweepSingleByObjectType(Hit, Eye, Eye + View.Vector() * TakedownRange, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn),
		FCollisionShape::MakeSphere(25.0f), Params))
	{
		return false;
	}

	AShooterNPC* Victim = Cast<AShooterNPC>(Hit.GetActor());
	if (!Victim || Victim->IsDead())
	{
		return false;
	}

	const FVector ToVictim = (Victim->GetActorLocation() - Character->GetActorLocation()).GetSafeNormal2D();
	const bool bBehind = FVector::DotProduct(Victim->GetActorForwardVector().GetSafeNormal2D(), ToVictim) >= FMath::Cos(FMath::DegreesToRadians(BehindHalfAngle));

	bool bUnaware = false;
	if (const AKochEnemyCharacter* Enemy = Cast<AKochEnemyCharacter>(Victim))
	{
		const UKochAwarenessComponent* Awareness = Enemy->GetAwareness();
		bUnaware = Awareness && (Awareness->GetState() == EKochAwareness::Unaware || Awareness->GetState() == EKochAwareness::Suspicious);
	}

	if (!bBehind && !bUnaware && !Victim->IsBlinded())
	{
		return false;
	}

	TakedownVictim = Victim;
	Victim->PrepareForTakedown(TakedownDuration + 0.5f);

	VictimStartLocation = Victim->GetActorLocation();
	VictimStartRotation = Victim->GetActorQuat();
	const FVector Forward = FRotator(0.0, View.Yaw, 0.0).Vector();
	VictimTargetLocation = Character->GetActorLocation() + Forward * TakedownDistance;
	VictimTargetLocation.Z = VictimStartLocation.Z;
	// from behind he stays turned away (a back stab); otherwise he is turned to face the blade
	VictimTargetRotation = FRotator(0.0, bBehind ? View.Yaw : View.Yaw + 180.0, 0.0).Quaternion();

	Phase = EPhase::Takedown;
	PhaseTime = 0.0f;
	TakedownStabs = 0;
	bQueued = false;

	Controller->SetIgnoreMoveInput(true);
	Controller->SetIgnoreLookInput(true);

	if (SwingSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, SwingSound, VictimTargetLocation);
	}
	return true;
}

void AKochKnife::UpdateTakedown(float DeltaSeconds)
{
	AShooterNPC* Victim = TakedownVictim.Get();

	// pull the victim into place (the code stand-in for a Motion Warping window)
	if (Victim && !Victim->IsDead() && PhaseTime <= TakedownAlignTime + DeltaSeconds)
	{
		const float Alpha = FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp(PhaseTime / TakedownAlignTime, 0.0f, 1.0f));
		Victim->SetActorLocationAndRotation(LerpKnifeLocation(VictimStartLocation, VictimTargetLocation, Alpha),
			FQuat::Slerp(VictimStartRotation, VictimTargetRotation, Alpha), false, nullptr, ETeleportType::TeleportPhysics);
	}

	// the view settles on the stab point
	if (APlayerController* Controller = GetHolderPlayerController(); Controller && Victim && PhaseTime < KnifeTakedownSecondStab)
	{
		FVector Eye;
		FRotator View;
		GetHolderView(Eye, View);
		const FVector Target = VictimTargetLocation + FVector(0.0, 0.0, TakedownLookHeight);
		const FRotator Desired = (Target - Eye).Rotation();
		Controller->SetControlRotation(FMath::RInterpTo(Controller->GetControlRotation(), Desired, DeltaSeconds, 10.0f));
	}

	// keyed view-model motion
	const int32 NumKeys = UE_ARRAY_COUNT(KnifeTakedownKeys);
	int32 Next = 1;
	while (Next < NumKeys - 1 && KnifeTakedownKeys[Next].Time < PhaseTime)
	{
		++Next;
	}
	const FKnifeKey& A = KnifeTakedownKeys[Next - 1];
	const FKnifeKey& B = KnifeTakedownKeys[Next];
	const float Alpha = FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp((PhaseTime - A.Time) / FMath::Max(B.Time - A.Time, UE_KINDA_SMALL_NUMBER), 0.0f, 1.0f));
	PoseLocation = LerpKnifeLocation(A.Location, B.Location, Alpha);
	PoseRotation = LerpKnifeRotation(A.Rotation, B.Rotation, Alpha);

	if (TakedownStabs == 0 && PhaseTime >= KnifeTakedownFirstStab)
	{
		++TakedownStabs;
		TakedownStab(true);
	}
	else if (TakedownStabs == 1 && PhaseTime >= KnifeTakedownSecondStab)
	{
		++TakedownStabs;
		TakedownStab(false);
	}

	if (PhaseTime >= TakedownDuration)
	{
		EndTakedown();
	}
}

void AKochKnife::TakedownStab(bool bLethal)
{
	AShooterNPC* Victim = TakedownVictim.Get();
	USkeletalMeshComponent* Body = Victim ? Victim->GetMesh() : nullptr;
	if (!Body)
	{
		return;
	}

	const FName Bone = Body->GetBoneIndex(TakedownBone) != INDEX_NONE ? TakedownBone : Body->GetBoneName(0);
	const FVector Point = Body->GetSocketLocation(Bone);
	FVector Eye;
	FRotator View;
	GetHolderView(Eye, View);
	const FVector Direction = (Point - Eye).GetSafeNormal();

	// the blade's hit, built by hand: the victim was pulled onto it
	FHitResult Hit(Victim, Body, Point, -Direction);
	Hit.BoneName = Bone;
	Hit.TraceStart = Eye;
	Hit.TraceEnd = Point;

	HitBody(Hit, Direction, bLethal ? KnifeTakedownDamage : StabDamage,
		bLethal ? UKochTakedownDamageType::StaticClass() : UKochMeleeDamageType::StaticClass());
}

void AKochKnife::EndTakedown()
{
	if (APlayerController* Controller = GetHolderPlayerController())
	{
		Controller->SetIgnoreMoveInput(false);
		Controller->SetIgnoreLookInput(false);
	}
	TakedownVictim = nullptr;
	Phase = EPhase::Idle;
	PhaseTime = 0.0f;
	PoseLocation = FVector::ZeroVector;
	PoseRotation = FRotator::ZeroRotator;
}
