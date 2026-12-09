// See KochRecoilComponent.h.

#include "Player/KochRecoilComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Shakes/PerlinNoiseCameraShakePattern.h"
#include "Shakes/WaveOscillatorCameraShakePattern.h"

UKochFireCameraShake::UKochFireCameraShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// full-auto fire restarts the one instance instead of stacking ten a second
	bSingleInstance = true;

	UPerlinNoiseCameraShakePattern* Pattern = CastChecked<UPerlinNoiseCameraShakePattern>(GetRootShakePattern());
	Pattern->Duration = 0.14f;
	Pattern->BlendInTime = 0.01f;
	Pattern->BlendOutTime = 0.10f;

	// degrees
	Pattern->Pitch.Amplitude = 0.20f;
	Pattern->Pitch.Frequency = 18.0f;
	Pattern->Yaw.Amplitude = 0.20f;
	Pattern->Yaw.Frequency = 14.0f;
	Pattern->Roll.Amplitude = 0.20f;
	Pattern->Roll.Frequency = 12.0f;

	// cm along the view: the shove of the stock
	Pattern->X.Amplitude = 0.5f;
	Pattern->X.Frequency = 20.0f;
}

UKochCameraPunchShake::UKochCameraPunchShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UWaveOscillatorCameraShakePattern>(TEXT("RootShakePattern")))
{
	// each shot restarts the snap, so full auto reads as a train of distinct kicks
	bSingleInstance = true;

	UWaveOscillatorCameraShakePattern* Pattern = CastChecked<UWaveOscillatorCameraShakePattern>(GetRootShakePattern());
	Pattern->Duration = 0.05f;   // one half wave of the 10 Hz oscillators: up and back, no swing past rest
	Pattern->BlendInTime = 0.0f;   // the snap is instant; only the settle is eased
	Pattern->BlendOutTime = 0.015f;

	// zero start offset: every wave starts at rest and peaks a quarter period (~25 ms) after the shot
	Pattern->Pitch.Amplitude = 0.75f;  // degrees, muzzle up
	Pattern->Pitch.Frequency = 10.0f;
	Pattern->Pitch.InitialOffsetType = EInitialWaveOscillatorOffsetType::Zero;
	Pattern->Roll.Amplitude = 0.5f;    // degrees, the stock rolls off the shoulder
	Pattern->Roll.Frequency = 10.0f;
	Pattern->Roll.InitialOffsetType = EInitialWaveOscillatorOffsetType::Zero;
	Pattern->X.Amplitude = -0.8f;      // cm, back toward the shooter
	Pattern->X.Frequency = 10.0f;
	Pattern->X.InitialOffsetType = EInitialWaveOscillatorOffsetType::Zero;
	Pattern->Yaw.Amplitude = 0.0f;
	Pattern->Y.Amplitude = 0.0f;
	Pattern->Z.Amplitude = 0.0f;
	Pattern->FOV.Amplitude = 0.0f;
}

UKochRecoilComponent::UKochRecoilComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	FireShake = UKochFireCameraShake::StaticClass();
	PunchShake = UKochCameraPunchShake::StaticClass();
}

void UKochRecoilComponent::AddKick(const FKochRecoilSpec& Recoil, float PunchScale)
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* Player = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!Player)
	{
		return;
	}

	PendingKick.X += Recoil.PitchKick;
	PendingKick.Y += FMath::FRandRange(-Recoil.YawKick, Recoil.YawKick);
	RecoveryFraction = Recoil.RecoveryFraction;
	RecoveryDelay = Recoil.RecoveryDelay;
	RecoverySpeed = Recoil.RecoverySpeed;
	TimeSinceShot = 0.0f;

	// the shot's own frame already shows part of the kick: this runs from input processing, before the camera reads
	// the control rotation, so there is no frame where the gun has fired but the view has not moved
	const FRotator Rotation = Player->GetControlRotation();
	AccountPlayerInput(Rotation);
	const FVector2D Now = PendingKick * ImmediateKick;
	PendingKick -= Now;
	Recoverable += Now * RecoveryFraction;
	ApplyStep(Player, Rotation, Now);

	if (!IsComponentTickEnabled())
	{
		SetComponentTickEnabled(true);
	}

	if (Player->PlayerCameraManager)
	{
		const float Scale = ShakeScale * Recoil.ShakeScale;
		if (FireShake && Scale > 0.0f)
		{
			Player->PlayerCameraManager->StartCameraShake(FireShake, Scale);
		}
		if (PunchShake && PunchScale * ShakeScale > 0.0f)
		{
			Player->PlayerCameraManager->StartCameraShake(PunchShake, PunchScale * ShakeScale);
		}
	}
}

void UKochRecoilComponent::AccountPlayerInput(const FRotator& Rotation)
{
	// whatever the player did since the last write counts against the recovery: pulling down against the climb is
	// their own recovery, and giving it back a second time would drag the aim below the target
	if (!bHasLastControlRotation)
	{
		return;
	}
	const float PlayerPitch = FRotator::NormalizeAxis(Rotation.Pitch - LastControlRotation.Pitch);
	const float PlayerYaw = FRotator::NormalizeAxis(Rotation.Yaw - LastControlRotation.Yaw);
	if (Recoverable.X > 0.0 && PlayerPitch < 0.0f)
	{
		Recoverable.X = FMath::Max(0.0, Recoverable.X + PlayerPitch);
	}
	if (Recoverable.Y * PlayerYaw < 0.0)
	{
		Recoverable.Y = FMath::Sign(Recoverable.Y) * FMath::Max(0.0, FMath::Abs(Recoverable.Y) - FMath::Abs(PlayerYaw));
	}
}

void UKochRecoilComponent::ApplyStep(APlayerController* Player, FRotator Rotation, const FVector2D& Step)
{
	const float MinPitch = Player->PlayerCameraManager ? Player->PlayerCameraManager->ViewPitchMin : -89.0f;
	const float MaxPitch = Player->PlayerCameraManager ? Player->PlayerCameraManager->ViewPitchMax : 89.0f;
	Rotation.Pitch = FMath::Clamp(FRotator::NormalizeAxis(Rotation.Pitch) + Step.X, MinPitch, MaxPitch);
	Rotation.Yaw += Step.Y;
	Player->SetControlRotation(Rotation);

	LastControlRotation = Rotation;
	bHasLastControlRotation = true;
}

void UKochRecoilComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* Player = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!Player)
	{
		Stop();
		return;
	}

	const FRotator Rotation = Player->GetControlRotation();
	AccountPlayerInput(Rotation);

	TimeSinceShot += DeltaTime;

	// frame-rate independent exponential approach
	FVector2D Step = PendingKick * (1.0 - FMath::Exp(-KickSpeed * DeltaTime));
	PendingKick -= Step;
	Recoverable += Step * RecoveryFraction;

	if (TimeSinceShot >= RecoveryDelay)
	{
		const FVector2D Back = Recoverable * (1.0 - FMath::Exp(-RecoverySpeed * DeltaTime));
		Recoverable -= Back;
		Step -= Back;
	}

	ApplyStep(Player, Rotation, Step);

	// under a hundredth of a degree left: done
	if (PendingKick.SizeSquared() < 1.e-4 && Recoverable.SizeSquared() < 1.e-4)
	{
		Stop();
	}
}

void UKochRecoilComponent::Stop()
{
	PendingKick = FVector2D::ZeroVector;
	Recoverable = FVector2D::ZeroVector;
	bHasLastControlRotation = false;
	SetComponentTickEnabled(false);
}
