// See KochPepperSpray.h.

#include "Combat/KochPepperSpray.h"
#include "Combat/KochImpactEffects.h"
#include "Combat/KochStatusComponent.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "Variant_Shooter/AI/ShooterNPC.h"

namespace
{
	const FName SprayHeadBone("head");

	/** Rough face radius (cm): a face counts as sprayed when any of it is inside the cone. */
	constexpr float SprayFaceRadius = 15.0f;
}

AKochPepperSpray::AKochPepperSpray()
{
	ItemSlot = EKochItemSlot::Tool;
	EquipTime = 0.3f;
	// can upright in the fist, nozzle forward
	RestOffset = FTransform(FRotator(0.0, -6.0, 0.0), FVector(32.0, 12.0, -14.0));
	// fist round the can's body like a pistol grip: wrist behind, index finger just under the shoulder (body z -5..5 cm)
	HandGrip = FTransform(FQuat::Identity, FVector(0.0, 0.0, 1.5));
}

void AKochPepperSpray::BeginPlay()
{
	Super::BeginPlay();

	SprayLeft = Capacity;
}

void AKochPepperSpray::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(SprayTimer);
	if (Hiss)
	{
		Hiss->Stop();
	}
	Super::EndPlay(EndPlayReason);
}

void AKochPepperSpray::StartPrimaryUse()
{
	if (!IsEquipped() || bSpraying)
	{
		return;
	}

	if (SprayLeft <= 0.0f)
	{
		if (EmptySound)
		{
			UGameplayStatics::PlaySoundAtLocation(this, EmptySound, GetActorLocation());
		}
		return;
	}

	bSpraying = true;
	if (HissSound)
	{
		if (!Hiss)
		{
			Hiss = UGameplayStatics::SpawnSoundAttached(HissSound, ViewRoot, NAME_None, FVector::ZeroVector, EAttachLocation::KeepRelativeOffset, false, 1.0f, 1.0f, 0.0f, nullptr, nullptr, false);
		}
		if (Hiss)
		{
			Hiss->FadeIn(0.03f);
		}
	}

	SprayTick();
	GetWorldTimerManager().SetTimer(SprayTimer, this, &AKochPepperSpray::SprayTick, SprayInterval, true);
}

void AKochPepperSpray::StopPrimaryUse()
{
	if (!bSpraying)
	{
		return;
	}

	bSpraying = false;
	GetWorldTimerManager().ClearTimer(SprayTimer);
	if (Hiss)
	{
		Hiss->FadeOut(0.08f, 0.0f);
	}
}

void AKochPepperSpray::SprayTick()
{
	SprayLeft -= SprayInterval;
	if (SprayLeft <= 0.0f)
	{
		SprayLeft = 0.0f;
		StopPrimaryUse();
		return;
	}

	FVector Eye;
	FRotator View;
	GetHolderView(Eye, View);
	const FVector Direction = View.Vector();

	if (UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>())
	{
		// forced past the FX budget: the player must always see his own spray
		Impacts->SpawnFX(MistSystem, Eye + View.RotateVector(NozzleOffset), View, true);
	}

	BlindTargets(Eye, Direction);
}

void AKochPepperSpray::BlindTargets(const FVector& Eye, const FVector& Direction) const
{
	UWorld* World = GetWorld();
	const ACharacter* Character = Holder.Get();

	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochPepperSpray), false, Character);
	Params.AddIgnoredActor(this);
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, Eye + Direction * (Range * 0.5f), FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Range * 0.5f + SprayFaceRadius), Params);

	const float CosHalf = FMath::Cos(FMath::DegreesToRadians(ConeHalfAngle));
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AShooterNPC* Target = Cast<AShooterNPC>(Overlap.GetActor());
		if (!Target || Target->IsDead())
		{
			continue;
		}

		const USkeletalMeshComponent* Body = Target->GetMesh();
		const FVector Face = (Body && Body->GetBoneIndex(SprayHeadBone) != INDEX_NONE) ? Body->GetSocketLocation(SprayHeadBone) : Target->GetPawnViewLocation();
		const FVector ToFace = Face - Eye;
		const float Distance = static_cast<float>(ToFace.Size());
		if (Distance > Range + SprayFaceRadius || Distance < UE_KINDA_SMALL_NUMBER)
		{
			continue;
		}

		// inside the cone, widened by the face's own size at that distance
		const float Cos = static_cast<float>(FVector::DotProduct(ToFace / Distance, Direction));
		const float FaceAngle = FMath::Atan2(SprayFaceRadius, Distance);
		if (Cos < FMath::Cos(FMath::Min(FMath::Acos(CosHalf) + FaceAngle, UE_HALF_PI)))
		{
			continue;
		}

		// spray does not go through walls
		FHitResult Blocked;
		FCollisionQueryParams SightParams(SCENE_QUERY_STAT(KochPepperSpraySight), false, Character);
		SightParams.AddIgnoredActor(Target);
		if (World->LineTraceSingleByChannel(Blocked, Eye, Face, ECC_Visibility, SightParams))
		{
			continue;
		}

		Target->GetStatusComponent()->Blind(BlindTime, Holder.Get());
	}
}

void AKochPepperSpray::UpdatePose(float DeltaSeconds)
{
	// arm pushed forward while spraying, with the small shake of a thumb on the button
	PressAlpha = FMath::FInterpTo(PressAlpha, bSpraying ? 1.0f : 0.0f, DeltaSeconds, 14.0f);
	const float Shake = bSpraying ? static_cast<float>(FMath::Sin(GetWorld()->GetTimeSeconds() * 47.0)) * 0.25f : 0.0f;
	PoseLocation = FVector(6.0 * PressAlpha, -2.0 * PressAlpha, 1.5 * PressAlpha + Shake);
	PoseRotation = FRotator(-3.0 * PressAlpha, 0.0, Shake * 2.0f);
}
