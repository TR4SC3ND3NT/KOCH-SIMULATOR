// See KochPlayerAnimInstance.h.

#include "Player/KochPlayerAnimInstance.h"
#include "Player/KochStanceComponent.h"
#include "Variant_Shooter/ShooterCharacter.h"
#include "Animation/AnimSequenceBase.h"

void UKochPlayerAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	if (const APawn* Pawn = TryGetPawnOwner())
	{
		Stance = Pawn->FindComponentByClass<UKochStanceComponent>();
	}
}

void UKochPlayerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	if (const UKochStanceComponent* StanceComponent = Stance.Get())
	{
		bAiming = StanceComponent->IsAiming();
		bSprinting = StanceComponent->IsSprinting();
	}
	const AShooterCharacter* Shooter = Cast<AShooterCharacter>(TryGetPawnOwner());
	bWeaponDrawn = Shooter && Shooter->HasWeaponDrawn();

	const float Target = (bWeaponDrawn && !IsSlotActive(UpperBodySlot)) ? 1.0f : 0.0f;
	LeftHandIKAlpha = FMath::FInterpConstantTo(LeftHandIKAlpha, Target, DeltaSeconds, LeftHandIKBlendSpeed);

	// jump and land as one-shot clips: the take-off when leaving the ground upwards, the landing after a real fall
	if (bIsInAir)
	{
		const APawn* Pawn = TryGetPawnOwner();
		if (!bWasInAir && JumpStartClip && Pawn && Pawn->GetVelocity().Z > 100.0)
		{
			PlaySlotAnimationAsDynamicMontage(JumpStartClip, JumpSlot, 0.1f, 0.25f);
		}
		AirTime += DeltaSeconds;
	}
	else
	{
		if (bWasInAir && LandClip && AirTime >= MinFallForLand)
		{
			PlaySlotAnimationAsDynamicMontage(LandClip, JumpSlot, 0.05f, 0.3f);
		}
		AirTime = 0.0f;
	}
	bWasInAir = bIsInAir;
}
