// Player-hurt feedback: a view jolt toward the shooter, blood at the screen edge (post-process material), heartbeat at low
// health and tinnitus after a close blast. Also the shared "view punch" for melee impacts (AKochKnife).
// Owner: the player character; created on the first hit by NotifyDamaged (one line in AShooterCharacter::TakeDamage).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "KochHurtFeedbackComponent.generated.h"

class ACharacter;
class AController;
class UAudioComponent;
class UCameraComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USoundBase;
struct FDamageEvent;

UCLASS(ClassGroup=(Koch), meta=(BlueprintSpawnableComponent))
class KOCHSIMULATOR_API UKochHurtFeedbackComponent : public UActorComponent
{
	GENERATED_BODY()

public:

	UKochHurtFeedbackComponent();

	/** Call from the victim's TakeDamage after health is reduced. Adds this component to Victim on first use. HealthFraction: health left, 0..1. */
	static void NotifyDamaged(ACharacter* Victim, float Damage, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser, float HealthFraction);

	/** The component on Character, created and registered if missing. Null for a null character. */
	static UKochHurtFeedbackComponent* FindOrAdd(ACharacter* Character);

	/** Kicks the view by Punch (degrees, pitch up / yaw right positive); it springs back by itself. */
	void AddViewPunch(const FRotator& Punch);

	/** Health left (0..1) for the low-health blood and heartbeat; NotifyDamaged sets it. */
	void SetHealthFraction(float HealthFraction);

	/** Ticks only while a jolt or a blood flash is settling. */
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Post-process material with scalar Flash, scalar LowHealth and vector HitDirection (screen space, x right, y down). */
	UPROPERTY(EditAnywhere, Category="Hurt")
	TSoftObjectPtr<UMaterialInterface> HurtMaterial;

	/** Looping heartbeat under LowHealthThreshold, louder as health drops. */
	UPROPERTY(EditAnywhere, Category="Hurt")
	TSoftObjectPtr<USoundBase> HeartbeatSound;

	/** Ringing after a close blast (radial damage within BlastRadius). */
	UPROPERTY(EditAnywhere, Category="Hurt")
	TSoftObjectPtr<USoundBase> TinnitusSound;

	/** Health share below which the screen edge stays bloody and the heart is heard. */
	UPROPERTY(EditAnywhere, Category="Hurt", meta=(ClampMin=0, ClampMax=1))
	float LowHealthThreshold = 0.35f;

	/** Damage of one hit that gives the full jolt and flash; smaller hits scale down. */
	UPROPERTY(EditAnywhere, Category="Hurt", meta=(ClampMin=1))
	float DamageForFullEffect = 100.0f;

	/** Jolt of a full-strength hit (degrees): yaw toward the shooter, pitch up. */
	UPROPERTY(EditAnywhere, Category="Hurt", meta=(ClampMin=0, Units="deg"))
	float MaxJoltYaw = 2.5f;

	UPROPERTY(EditAnywhere, Category="Hurt", meta=(ClampMin=0, Units="deg"))
	float MaxJoltPitch = 1.8f;

	/** Spring-back rate of a view punch (1/s): 10 settles in about 0.3 s. */
	UPROPERTY(EditAnywhere, Category="Hurt", meta=(ClampMin=0.1))
	float PunchRecoverRate = 10.0f;

	/** Seconds the blood flash takes to fade. */
	UPROPERTY(EditAnywhere, Category="Hurt", meta=(ClampMin=0.05, Units="s"))
	float FlashFadeTime = 0.8f;

	/** A radial hit closer than this (cm) to the blast centre rings the ears. */
	UPROPERTY(EditAnywhere, Category="Hurt", meta=(ClampMin=0, Units="cm"))
	float BlastRadius = 800.0f;

private:

	void UpdateHeartbeat();
	void ApplyMaterialParameters() const;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HurtMID;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Heartbeat;

	UPROPERTY(Transient)
	TObjectPtr<UCameraComponent> Camera;

	/** Punch still applied to the control rotation (degrees). */
	FRotator PunchOffset = FRotator::ZeroRotator;

	float Flash = 0.0f;
	float HealthLeft = 1.0f;

	/** Screen-space direction of the last shooter (x right, y down). */
	FVector2D HitDirection = FVector2D::ZeroVector;
};
