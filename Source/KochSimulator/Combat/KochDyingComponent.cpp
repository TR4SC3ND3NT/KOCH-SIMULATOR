// See KochDyingComponent.h.

#include "Combat/KochDyingComponent.h"
#include "Combat/KochDamageTypes.h"
#include "Combat/KochHitReactionComponent.h"
#include "Combat/KochImpactEffects.h"
#include "Combat/KochStatusComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	const FName DyingPelvis("pelvis");
	const FName DyingChest("spine_04");
	const FName DyingChestFallback("spine_02");
	const FName DyingHead("head");
	const FName DyingHandL("hand_l");
	const FName DyingHandR("hand_r");
	const FName DyingForearmL("lowerarm_l");
	const FName DyingForearmR("lowerarm_r");
	const FName DyingCalfL("calf_l");
	const FName DyingCalfR("calf_r");

	/** True when Bone is Ancestor or lies below it. */
	bool DyingBoneUnder(const USkeletalMeshComponent* Body, FName Bone, const TCHAR* AncestorPrefix)
	{
		for (FName Current = Bone; !Current.IsNone(); Current = Body ? Body->GetParentBone(Current) : NAME_None)
		{
			if (Current.ToString().StartsWith(AncestorPrefix))
			{
				return true;
			}
		}
		return false;
	}
}

UKochDyingComponent::UKochDyingComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UKochDyingComponent::BeginPlay()
{
	Super::BeginPlay();

	HitReaction = GetOwner()->FindComponentByClass<UKochHitReactionComponent>();
	Status = GetOwner()->FindComponentByClass<UKochStatusComponent>();
}

void UKochDyingComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		FTimerManager& Timers = World->GetTimerManager();
		Timers.ClearTimer(EffortTimer);
		Timers.ClearTimer(BleedTimer);
		Timers.ClearTimer(PleaTimer);
	}
	Super::EndPlay(EndPlayReason);
}

float UKochDyingComponent::Speak(EKochVoiceCue Cue) const
{
	UKochVoiceSubsystem* Voices = GetWorld()->GetSubsystem<UKochVoiceSubsystem>();
	return Voices ? Voices->Speak(GetOwner(), Voice, Cue, VoicePitch) : 0.0f;
}

bool UKochDyingComponent::ShouldDieSlowly(const FKochDamageInfo& Info) const
{
	const bool bTakedown = Info.DamageType && Info.DamageType->IsChildOf(UKochTakedownDamageType::StaticClass());
	if (bDying || Info.IsHeadshot() || bTakedown || Info.Zone == EKochHitZone::None || !HitReaction || !HitReaction->HasPhysicsBodies())
	{
		return false;
	}
	// a big round at point blank folds a man at once
	if (Info.GetGoreScale() >= 1.6f)
	{
		return false;
	}
	return FMath::FRand() < (Info.Zone == EKochHitZone::Torso ? DyingChanceTorso : DyingChanceLimb);
}

void UKochDyingComponent::StartDying(const FKochDamageInfo& Info, const AActor* Attacker)
{
	if (bDying || !HitReaction || !HitReaction->GetBody())
	{
		return;
	}

	StopSurrenderPleas();
	bDying = true;
	bCalledForHelp = false;
	DyingStart = GetWorld()->GetTimeSeconds();
	BleedTime = FMath::FRandRange(BleedOutTime.X, BleedOutTime.Y);
	AttackerActor = Attacker;
	AttackerLocation = Attacker ? Attacker->GetActorLocation() : GetOwner()->GetActorLocation() - Info.ShotDirection * 500.0f;

	USkeletalMeshComponent* Body = HitReaction->GetBody();
	WoundBone = Body->GetBoneIndex(Info.BoneName) != INDEX_NONE ? Info.BoneName : DyingChestFallback;
	bChoking = DyingBoneUnder(Body, Info.BoneName, TEXT("neck"));
	LastTrailPoint = Body->GetSocketLocation(DyingPelvis);

	// crawl away from the shooter, angled a little so it does not look scripted
	CrawlLeft = FMath::FRand() < CrawlChance ? FMath::FRandRange(0.5f, 1.0f) * MaxCrawlDistance : 0.0f;
	const FVector Away = (GetOwner()->GetActorLocation() - AttackerLocation).GetSafeNormal2D();
	CrawlDirection = Away.RotateAngleAxis(FMath::FRandRange(-35.0f, 35.0f), FVector::UpVector);

	if (Status)
	{
		Status->SetDowned(true);
	}

	FTimerManager& Timers = GetWorld()->GetTimerManager();
	// first effort once the fall has settled (UKochHitReactionComponent::DyingFallTime + hold)
	Timers.SetTimer(EffortTimer, this, &UKochDyingComponent::Effort, 1.2f, false);
	Timers.SetTimer(BleedTimer, this, &UKochDyingComponent::BleedOut, BleedTime, false);
}

void UKochDyingComponent::StopDying()
{
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.ClearTimer(EffortTimer);
	Timers.ClearTimer(BleedTimer);
	StopSurrenderPleas();
	if (bDying && Status)
	{
		Status->SetDowned(false);
	}
	bDying = false;
}

void UKochDyingComponent::BleedOut()
{
	if (!bDying)
	{
		return;
	}

	StopDying();
	// the last breath, then nothing
	Speak(EKochVoiceCue::DyingBreath);
	if (HitReaction)
	{
		HitReaction->GoLimp(1.6f);
	}
	OnBledOut.Broadcast();
}

void UKochDyingComponent::Effort()
{
	USkeletalMeshComponent* Body = HitReaction ? HitReaction->GetBody() : nullptr;
	if (!bDying || !Body)
	{
		return;
	}

	// strength drains with the blood: full at the fall, a quarter near the end
	const float Elapsed = static_cast<float>(GetWorld()->GetTimeSeconds() - DyingStart);
	const float Strength = FMath::Lerp(1.0f, 0.25f, FMath::Clamp(Elapsed / BleedTime, 0.0f, 1.0f));

	const float Roll = FMath::FRand();
	if (CrawlLeft > 0.0f && Roll < 0.6f)
	{
		CrawlPull(*Body, Strength);
	}
	else if (Roll < 0.75f)
	{
		Clutch(*Body, Strength);
	}
	else if (Roll < 0.9f)
	{
		Reach(*Body, Strength);
	}
	else
	{
		Spasm(*Body, Strength);
	}

	// voice: a call for help early on, then wet breathing (gurgling with a throat wound)
	if (!bCalledForHelp && Elapsed > 1.5f && FMath::FRand() < 0.5f)
	{
		bCalledForHelp = Speak(EKochVoiceCue::CallForHelp) > 0.0f;
	}
	else if (FMath::FRand() < 0.55f)
	{
		Speak(bChoking ? EKochVoiceCue::Choke : EKochVoiceCue::DyingBreath);
	}

	DropTrail(Body->GetSocketLocation(DyingPelvis));

	const float Next = FMath::FRandRange(EffortInterval.X, EffortInterval.Y) / FMath::Max(Strength, 0.35f);
	GetWorld()->GetTimerManager().SetTimer(EffortTimer, this, &UKochDyingComponent::Effort, Next, false);
}

void UKochDyingComponent::Kick(USkeletalMeshComponent& Body, FName Bone, const FVector& VelocityChange) const
{
	if (Body.GetBodyInstance(Bone))
	{
		Body.AddImpulse(VelocityChange, Bone, true);
	}
}

void UKochDyingComponent::CrawlPull(USkeletalMeshComponent& Body, float Strength)
{
	// one arm reaches ahead and drags the chest after it; the pelvis follows a little
	const FName Hand = bLeftHand ? DyingHandL : DyingHandR;
	bLeftHand = !bLeftHand;
	const FName Chest = Body.GetBodyInstance(DyingChest) ? DyingChest : DyingChestFallback;

	Kick(Body, Hand, (CrawlDirection * CrawlHandSpeed + FVector(0.0, 0.0, CrawlHandSpeed * 0.45f)) * Strength);
	Kick(Body, Chest, (CrawlDirection * CrawlChestSpeed + FVector(0.0, 0.0, CrawlChestSpeed * 0.3f)) * Strength);
	Kick(Body, DyingPelvis, CrawlDirection * (CrawlChestSpeed * 0.55f * Strength));
	CrawlLeft -= CrawlChestSpeed * 0.12f * Strength; // ~one pull's worth of ground (cm)
}

void UKochDyingComponent::Clutch(USkeletalMeshComponent& Body, float Strength) const
{
	// both hands go to the wound and press
	const FVector Wound = Body.GetSocketLocation(WoundBone);
	for (const FName Hand : {DyingHandL, DyingHandR})
	{
		const FVector ToWound = (Wound - Body.GetSocketLocation(Hand)).GetSafeNormal();
		Kick(Body, Hand, ToWound * (ClutchSpeed * Strength));
	}
}

void UKochDyingComponent::Reach(USkeletalMeshComponent& Body, float Strength) const
{
	// one hand up toward the man who shot him (or a comrade, or nothing)
	const FName Hand = FMath::RandBool() ? DyingHandL : DyingHandR;
	const FName Forearm = Hand == DyingHandL ? DyingForearmL : DyingForearmR;
	const FVector Target = (AttackerActor.IsValid() ? AttackerActor->GetActorLocation() : AttackerLocation) + FVector(0.0, 0.0, 80.0);
	const FVector Toward = (Target - Body.GetSocketLocation(Hand)).GetSafeNormal();
	Kick(Body, Hand, (Toward + FVector(0.0, 0.0, 0.6)).GetSafeNormal() * (ReachSpeed * Strength));
	Kick(Body, Forearm, (Toward + FVector(0.0, 0.0, 0.8)).GetSafeNormal() * (ReachSpeed * 0.5f * Strength));
	Kick(Body, DyingHead, FVector(0.0, 0.0, 60.0 * Strength));
}

void UKochDyingComponent::Spasm(USkeletalMeshComponent& Body, float Strength) const
{
	// legs kick, the body arches
	for (const FName Calf : {DyingCalfL, DyingCalfR})
	{
		const FVector Random = FVector(FMath::FRandRange(-1.0f, 1.0f), FMath::FRandRange(-1.0f, 1.0f), 0.6f).GetSafeNormal();
		Kick(Body, Calf, Random * (170.0f * Strength));
	}
	Kick(Body, DyingChestFallback, FVector(0.0, 0.0, 90.0 * Strength));
}

void UKochDyingComponent::DropTrail(const FVector& Pelvis)
{
	if (FVector::DistSquared2D(Pelvis, LastTrailPoint) < FMath::Square(TrailSpacing))
	{
		return;
	}
	LastTrailPoint = Pelvis;

	const UKochHitReactionSet* Reactions = HitReaction ? HitReaction->GetReactions() : nullptr;
	UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>();
	if (Reactions && Reactions->BloodEffects && Impacts)
	{
		Impacts->SpawnBloodDrip(*Reactions->BloodEffects, Pelvis, GetOwner(), FMath::FRandRange(TrailDropRadius.X, TrailDropRadius.Y));
	}
}

bool UKochDyingComponent::ShouldSurrender(const FKochDamageInfo& Info) const
{
	if (bDying || Info.Zone != EKochHitZone::Leg || !HitReaction || !HitReaction->GetBody() || (Status && Status->IsSurrendered()))
	{
		return false;
	}
	const bool bShin = DyingBoneUnder(HitReaction->GetBody(), Info.BoneName, TEXT("calf"));
	return FMath::FRand() < (bShin ? SurrenderChanceShin : SurrenderChanceThigh);
}

void UKochDyingComponent::StartSurrenderPleas()
{
	Plea();
}

void UKochDyingComponent::StopSurrenderPleas()
{
	GetWorld()->GetTimerManager().ClearTimer(PleaTimer);
}

void UKochDyingComponent::Plea()
{
	Speak(EKochVoiceCue::Surrender);
	GetWorld()->GetTimerManager().SetTimer(PleaTimer, this, &UKochDyingComponent::Plea, FMath::FRandRange(PleaInterval.X, PleaInterval.Y), false);
}
