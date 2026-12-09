// See KochHurtFeedbackComponent.h.

#include "Player/KochHurtFeedbackComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/AudioComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "Kismet/GameplayStatics.h"
#include "KochSimulatorCharacter.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "Sound/SoundBase.h"

namespace
{
	/** Loads a soft reference when its package exists (missing content is not an error before the setup script has run). */
	template <typename T>
	T* LoadHurtAsset(const TSoftObjectPtr<T>& Soft)
	{
		if (T* Loaded = Soft.Get())
		{
			return Loaded;
		}
		return (!Soft.IsNull() && FPackageName::DoesPackageExist(Soft.ToSoftObjectPath().GetLongPackageName())) ? Soft.LoadSynchronous() : nullptr;
	}

	const FName HurtFlashParam("Flash");
	const FName HurtLowHealthParam("LowHealth");
	const FName HurtDirectionParam("HitDirection");
}

UKochHurtFeedbackComponent::UKochHurtFeedbackComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	HurtMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/KochSimulator/Combat/FX/M_PP_KochHurt.M_PP_KochHurt")));
	HeartbeatSound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/KochSimulator/Combat/Audio/A_Heartbeat_Cue.A_Heartbeat_Cue")));
	TinnitusSound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/KochSimulator/Combat/Audio/A_Tinnitus_Cue.A_Tinnitus_Cue")));
}

UKochHurtFeedbackComponent* UKochHurtFeedbackComponent::FindOrAdd(ACharacter* Character)
{
	if (!Character)
	{
		return nullptr;
	}
	if (UKochHurtFeedbackComponent* Existing = Character->FindComponentByClass<UKochHurtFeedbackComponent>())
	{
		return Existing;
	}

	UKochHurtFeedbackComponent* Added = NewObject<UKochHurtFeedbackComponent>(Character, TEXT("KochHurtFeedback"));
	Character->AddInstanceComponent(Added);
	Added->RegisterComponent(); // runs BeginPlay when the owner is already playing
	return Added;
}

void UKochHurtFeedbackComponent::NotifyDamaged(ACharacter* Victim, float Damage, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser, float HealthFraction)
{
	// only the local player sees and hears this
	if (!Victim || !Victim->IsLocallyControlled() || !Victim->IsPlayerControlled() || Damage <= 0.0f)
	{
		return;
	}

	UKochHurtFeedbackComponent* Feedback = FindOrAdd(Victim);
	if (!Feedback)
	{
		return;
	}

	const float Strength = FMath::Clamp(Damage / Feedback->DamageForFullEffect, 0.25f, 1.0f);

	// where the hit came from: the shooter, else the causer, else back along the shot
	FVector From = FVector::ZeroVector;
	bool bHasSource = false;
	if (const APawn* Shooter = EventInstigator ? EventInstigator->GetPawn() : nullptr; Shooter && Shooter != Victim)
	{
		From = Shooter->GetActorLocation();
		bHasSource = true;
	}
	else if (DamageCauser && DamageCauser != Victim)
	{
		From = DamageCauser->GetActorLocation();
		bHasSource = true;
	}
	else if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent& Point = static_cast<const FPointDamageEvent&>(DamageEvent);
		From = Victim->GetActorLocation() - Point.ShotDirection * 500.0f;
		bHasSource = !Point.ShotDirection.IsNearlyZero();
	}

	FVector Eye;
	FRotator View;
	Victim->GetActorEyesViewPoint(Eye, View);
	if (bHasSource)
	{
		const FVector Local = View.UnrotateVector(From - Eye);
		Feedback->HitDirection = FVector2D(Local.Y, -Local.Z).GetSafeNormal();
		if (Feedback->HitDirection.IsNearlyZero())
		{
			Feedback->HitDirection = FVector2D(0.0, 1.0);
		}

		// the head turns a little toward the shooter: the player learns where it came from without a hit marker
		const float Yaw = static_cast<float>(FMath::Atan2(Local.Y, Local.X));
		Feedback->AddViewPunch(FRotator(Feedback->MaxJoltPitch * Strength, Feedback->MaxJoltYaw * Strength * FMath::Clamp(Yaw / (0.5f * UE_PI), -1.0f, 1.0f), 0.0f));
	}

	Feedback->Flash = FMath::Max(Feedback->Flash, 0.4f + 0.6f * Strength);
	Feedback->SetHealthFraction(HealthFraction);

	if (DamageEvent.IsOfType(FRadialDamageEvent::ClassID))
	{
		const FRadialDamageEvent& Radial = static_cast<const FRadialDamageEvent&>(DamageEvent);
		const float Distance = static_cast<float>(FVector::Dist(Radial.Origin, Victim->GetActorLocation()));
		if (Distance < Feedback->BlastRadius)
		{
			if (USoundBase* Ringing = LoadHurtAsset(Feedback->TinnitusSound))
			{
				UGameplayStatics::PlaySound2D(Victim, Ringing, FMath::GetMappedRangeValueClamped(FVector2f(0.0f, Feedback->BlastRadius), FVector2f(1.0f, 0.35f), Distance));
			}
			Feedback->Flash = 1.0f;
		}
	}

	Feedback->ApplyMaterialParameters();
	Feedback->SetComponentTickEnabled(true);
}

void UKochHurtFeedbackComponent::BeginPlay()
{
	Super::BeginPlay();

	const AKochSimulatorCharacter* Character = Cast<AKochSimulatorCharacter>(GetOwner());
	Camera = Character ? Character->GetFirstPersonCameraComponent() : GetOwner()->FindComponentByClass<UCameraComponent>();

	if (UMaterialInterface* Material = LoadHurtAsset(HurtMaterial); Material && Camera)
	{
		HurtMID = UMaterialInstanceDynamic::Create(Material, this);
		Camera->PostProcessSettings.WeightedBlendables.Array.Add(FWeightedBlendable(1.0f, HurtMID));
		ApplyMaterialParameters();
	}
}

void UKochHurtFeedbackComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Heartbeat)
	{
		Heartbeat->Stop();
	}
	if (Camera && HurtMID)
	{
		Camera->PostProcessSettings.WeightedBlendables.Array.RemoveAll([this](const FWeightedBlendable& Blendable) { return Blendable.Object == HurtMID; });
	}
	Super::EndPlay(EndPlayReason);
}

void UKochHurtFeedbackComponent::AddViewPunch(const FRotator& Punch)
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	AController* Controller = Pawn ? Pawn->GetController() : nullptr;
	if (!Controller)
	{
		return;
	}

	// applied at once (a jolt is instant), springs back in Tick
	Controller->SetControlRotation(Controller->GetControlRotation() + Punch);
	PunchOffset += Punch;
	SetComponentTickEnabled(true);
}

void UKochHurtFeedbackComponent::SetHealthFraction(float HealthFraction)
{
	HealthLeft = FMath::Clamp(HealthFraction, 0.0f, 1.0f);
	UpdateHeartbeat();
	ApplyMaterialParameters();
}

void UKochHurtFeedbackComponent::UpdateHeartbeat()
{
	const bool bLow = HealthLeft > 0.0f && HealthLeft < LowHealthThreshold;
	if (!bLow)
	{
		if (Heartbeat && Heartbeat->IsPlaying())
		{
			Heartbeat->FadeOut(HealthLeft <= 0.0f ? 0.1f : 1.0f, 0.0f);
		}
		return;
	}

	if (!Heartbeat)
	{
		USoundBase* Sound = LoadHurtAsset(HeartbeatSound);
		if (!Sound)
		{
			return;
		}
		Heartbeat = UGameplayStatics::CreateSound2D(this, Sound, 1.0f, 1.0f, 0.0f, nullptr, false, false);
	}
	if (Heartbeat)
	{
		// louder and a little faster as health runs out
		const float Danger = 1.0f - HealthLeft / LowHealthThreshold;
		Heartbeat->SetVolumeMultiplier(FMath::Lerp(0.45f, 1.0f, Danger));
		Heartbeat->SetPitchMultiplier(FMath::Lerp(1.0f, 1.25f, Danger));
		if (!Heartbeat->IsPlaying())
		{
			Heartbeat->FadeIn(0.5f);
		}
	}
}

void UKochHurtFeedbackComponent::ApplyMaterialParameters() const
{
	if (!HurtMID)
	{
		return;
	}
	const float Low = HealthLeft < LowHealthThreshold ? 1.0f - HealthLeft / LowHealthThreshold : 0.0f;
	HurtMID->SetScalarParameterValue(HurtFlashParam, Flash);
	HurtMID->SetScalarParameterValue(HurtLowHealthParam, Low);
	HurtMID->SetVectorParameterValue(HurtDirectionParam, FLinearColor(HitDirection.X, HitDirection.Y, 0.0f, 0.0f));
}

void UKochHurtFeedbackComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	bool bBusy = false;

	if (!PunchOffset.IsNearlyZero(0.01))
	{
		// exponential spring back; only the change is applied, so mouse input in between is kept
		const FRotator Remaining = PunchOffset * FMath::Exp(-PunchRecoverRate * DeltaTime);
		const FRotator Delta = Remaining - PunchOffset;
		PunchOffset = Remaining;
		const APawn* Pawn = Cast<APawn>(GetOwner());
		if (AController* Controller = Pawn ? Pawn->GetController() : nullptr)
		{
			Controller->SetControlRotation(Controller->GetControlRotation() + Delta);
		}
		bBusy = true;
	}
	else
	{
		PunchOffset = FRotator::ZeroRotator;
	}

	if (Flash > 0.0f)
	{
		Flash = FMath::Max(0.0f, Flash - DeltaTime / FlashFadeTime);
		ApplyMaterialParameters();
		bBusy = true;
	}

	if (!bBusy)
	{
		SetComponentTickEnabled(false);
	}
}
