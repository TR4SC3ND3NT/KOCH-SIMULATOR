// See KochHealthComponent.h.

#include "Combat/KochHealthComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Weapons/KochWeaponData.h"
#include "Weapons/KochHitConfirm.h"
#include "GameFramework/Actor.h"

EKochHitSide FKochDamageInfo::GetHitSide(const AActor& Victim, const FVector& ShotDirection)
{
	if (ShotDirection.IsNearlyZero())
	{
		return EKochHitSide::Front;
	}

	// the hit comes from where the shot travelled from
	const FVector From = Victim.GetActorRotation().UnrotateVector(-ShotDirection);
	const float Angle = FMath::RadiansToDegrees(FMath::Atan2(From.Y, From.X)); // 0 = front, +90 = right
	if (FMath::Abs(Angle) <= 45.0f)
	{
		return EKochHitSide::Front;
	}
	if (FMath::Abs(Angle) >= 135.0f)
	{
		return EKochHitSide::Back;
	}
	return Angle > 0.0f ? EKochHitSide::Right : EKochHitSide::Left;
}

UKochHealthComponent::UKochHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	ZoneDamageMultipliers.Add(EKochHitZone::Head, 4.0f);
	ZoneDamageMultipliers.Add(EKochHitZone::Torso, 1.0f);
	ZoneDamageMultipliers.Add(EKochHitZone::Arm, 0.5f);
	ZoneDamageMultipliers.Add(EKochHitZone::Leg, 0.5f);

	BoneZones.Add(FName("head"), EKochHitZone::Head);
	BoneZones.Add(FName("neck_01"), EKochHitZone::Head);
	BoneZones.Add(FName("pelvis"), EKochHitZone::Torso);
	BoneZones.Add(FName("upperarm_l"), EKochHitZone::Arm);
	BoneZones.Add(FName("upperarm_r"), EKochHitZone::Arm);
	BoneZones.Add(FName("thigh_l"), EKochHitZone::Leg);
	BoneZones.Add(FName("thigh_r"), EKochHitZone::Leg);
}

void UKochHealthComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!bHealthSet)
	{
		Health = MaxHealth;
		bHealthSet = true;
	}
}

void UKochHealthComponent::SetMaxHealth(float NewMaxHealth, bool bKeepFraction)
{
	if (bDead)
	{
		return;
	}

	NewMaxHealth = FMath::Max(NewMaxHealth, 1.0f);
	Health = (bKeepFraction && bHealthSet) ? Health / MaxHealth * NewMaxHealth : NewMaxHealth;
	MaxHealth = NewMaxHealth;
	bHealthSet = true;
}

float UKochHealthComponent::HandleDamage(float Damage, const FDamageEvent& DamageEvent, AController* EventInstigator, FKochDamageInfo* OutInfo)
{
	if (bDead || Damage <= 0.0f)
	{
		return 0.0f;
	}

	FKochDamageInfo Info = DescribeHit(Damage, DamageEvent, EventInstigator);
	if (bHeadshotKills && Info.Zone == EKochHitZone::Head && Damage >= HeadshotKillMinDamage)
	{
		Info.Damage = FMath::Max(Info.Damage, Health);
	}

	Health = FMath::Max(Health - Info.Damage, 0.0f);
	bDead = Health <= 0.0f;
	Info.bKilled = bDead;

	OnDamaged.Broadcast(Info);
	KochHitConfirm::Report(Info); // player's hit / kill confirm (Weapons/)
	if (OutInfo)
	{
		*OutInfo = Info;
	}

	return Info.Damage;
}

FKochDamageInfo UKochHealthComponent::DescribeHit(float Damage, const FDamageEvent& DamageEvent, AController* EventInstigator) const
{
	FKochDamageInfo Info;
	Info.Instigator = EventInstigator;
	Info.DamageType = DamageEvent.DamageTypeClass;
	Info.BaseDamage = Damage;

	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent& Point = static_cast<const FPointDamageEvent&>(DamageEvent);
		Info.BoneName = Point.HitInfo.BoneName;
		Info.HitLocation = Point.HitInfo.ImpactPoint;
		Info.ShotDirection = Point.ShotDirection.GetSafeNormal();
		Info.Zone = FindZone(Cast<USkinnedMeshComponent>(Point.HitInfo.GetComponent()), Info.BoneName);
	}
	else
	{
		Info.HitLocation = GetOwner()->GetActorLocation();
	}

	const float* Multiplier = ZoneDamageMultipliers.Find(Info.Zone);
	Info.Damage = Damage * (Multiplier ? *Multiplier : 1.0f) * UKochWeaponData::GetZoneDamageScale(EventInstigator, Info.Zone); // times the shooter's weapon zone factor
	return Info;
}

EKochHitZone UKochHealthComponent::FindZone(const USkinnedMeshComponent* Mesh, FName BoneName) const
{
	// pelvis is mapped, so on the default skeletons every bone resolves before the root
	for (FName Bone = BoneName; !Bone.IsNone(); Bone = Mesh ? Mesh->GetParentBone(Bone) : NAME_None)
	{
		if (const EKochHitZone* Zone = BoneZones.Find(Bone))
		{
			return *Zone;
		}
	}

	return EKochHitZone::None;
}
