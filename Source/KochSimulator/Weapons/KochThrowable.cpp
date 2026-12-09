// See KochThrowable.h.

#include "Weapons/KochThrowable.h"
#include "ShooterNPC.h"
#include "KochAlertSubsystem.h"
#include "Combat/KochStatusComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "Shakes/PerlinNoiseCameraShakePattern.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace KochThrowables
{
	/** Loose physics bodies pushed by one blast at most (corpses, props, spent cases). */
	constexpr int32 MaxPushedBodies = 24;

	/** Bounce sounds below this impact speed are skipped, and never more often than this (s). */
	constexpr float MinBounceSpeed = 150.0f;
	constexpr double MinBounceInterval = 0.12;
}

UKochBlastCameraShake::UKochBlastCameraShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	UPerlinNoiseCameraShakePattern* Pattern = CastChecked<UPerlinNoiseCameraShakePattern>(GetRootShakePattern());
	Pattern->Duration = 0.7f;
	Pattern->BlendInTime = 0.02f;
	Pattern->BlendOutTime = 0.5f;
	Pattern->Pitch.Amplitude = 1.6f;   // degrees at the epicentre; the world shake scales it down with distance
	Pattern->Pitch.Frequency = 12.0f;
	Pattern->Yaw.Amplitude = 1.0f;
	Pattern->Yaw.Frequency = 10.0f;
	Pattern->Roll.Amplitude = 1.4f;
	Pattern->Roll.Frequency = 9.0f;
	Pattern->Z.Amplitude = 2.0f;       // cm
	Pattern->Z.Frequency = 14.0f;
}

AKochThrowable::AKochThrowable()
{
	PrimaryActorTick.bCanEverTick = false;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetCollisionProfileName(FName("PhysicsActor"));
	Mesh->SetSimulatePhysics(true);
	Mesh->SetNotifyRigidBodyCollision(true);
	Mesh->SetUseCCD(true);   // small and fast: no tunnelling through thin walls
	// only store the override here: SetMassOverrideInKg recomputes mass and reads physical materials, which logs a
	// LogPhysics error during CDO construction (no GEngine yet) and fails the cook; the body applies it when created
	Mesh->BodyInstance.SetMassOverride(0.45f, true);
	Mesh->SetLinearDamping(0.1f);
	Mesh->SetAngularDamping(0.6f);

	// placeholder shape until a model is assigned in the Blueprint: a ~6.5 cm ball
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Sphere.Succeeded())
	{
		Mesh->SetStaticMesh(Sphere.Object);
		Mesh->SetRelativeScale3D(FVector(0.065f));
	}

	BlastLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("Blast Light"));
	BlastLight->SetupAttachment(Mesh);
	BlastLight->SetUsingAbsoluteRotation(true);
	BlastLight->SetUsingAbsoluteScale(true);
	BlastLight->SetIntensityUnits(ELightUnits::Candelas);
	BlastLight->SetIntensity(60000.0f);
	BlastLight->SetAttenuationRadius(1800.0f);
	BlastLight->SetLightColor(FLinearColor(1.0f, 0.78f, 0.55f));
	BlastLight->SetCastShadows(false);
	BlastLight->SetVisibility(false);

	BlastShake = UKochBlastCameraShake::StaticClass();
}

void AKochThrowable::BeginPlay()
{
	Super::BeginPlay();

	Mesh->OnComponentHit.AddDynamic(this, &AKochThrowable::OnBounce);

	// it leaves the hand just outside the thrower's capsule: pawns are ignored until it is clear of them
	// (rigid bodies do not honour IgnoreActorWhenMoving), then it bounces off people like off anything else
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	GetWorldTimerManager().SetTimer(PawnCollisionTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	}), 0.3f, false);
	GetWorldTimerManager().SetTimer(FuseTimer, this, &AKochThrowable::Detonate, FuseTime, false);
}

void AKochThrowable::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(FuseTimer);
	GetWorldTimerManager().ClearTimer(LightTimer);
	GetWorldTimerManager().ClearTimer(PawnCollisionTimer);
	Super::EndPlay(EndPlayReason);
}

void AKochThrowable::Launch(const FVector& Velocity)
{
	Mesh->SetPhysicsLinearVelocity(Velocity);
	Mesh->SetPhysicsAngularVelocityInDegrees(FMath::VRand() * FMath::FRandRange(360.0f, 900.0f));
}

void AKochThrowable::OnBounce(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	const double Now = GetWorld()->GetTimeSeconds();
	const float Speed = Mesh->GetPhysicsLinearVelocity().Size();
	if (!BounceSound || bDetonated || Speed < KochThrowables::MinBounceSpeed || Now - LastBounceTime < KochThrowables::MinBounceInterval)
	{
		return;
	}
	LastBounceTime = Now;
	UGameplayStatics::PlaySoundAtLocation(this, BounceSound, Hit.ImpactPoint, FRotator::ZeroRotator, FMath::Clamp(Speed / 900.0f, 0.2f, 1.0f));
}

bool AKochThrowable::HasLineOfSight(const FVector& Origin, const FVector& Point, const AActor* Target) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochBlastSight), false, this);
	Params.AddIgnoredActor(Target);
	FHitResult Hit;
	return !GetWorld()->LineTraceSingleByChannel(Hit, Origin, Point, ECC_Visibility, Params);
}

void AKochThrowable::Detonate()
{
	if (bDetonated)
	{
		return;
	}
	bDetonated = true;

	// a hand's width off the floor, so the visibility tests do not start inside it
	const FVector Origin = Mesh->GetComponentLocation() + FVector(0.0, 0.0, 10.0);
	UWorld* World = GetWorld();

	Mesh->SetSimulatePhysics(false);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetVisibility(false);

	BlastLight->SetWorldLocation(Origin);
	BlastLight->SetVisibility(true);
	World->GetTimerManager().SetTimer(LightTimer, this, &AKochThrowable::EndLight, Kind == EKochThrowableKind::Flashbang ? 0.12f : 0.08f, false);

	if (DetonationSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, DetonationSound, Origin);
	}
	if (DetonationEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, DetonationEffect, Origin, FRotator::ZeroRotator, FVector::OneVector, true, true, ENCPoolMethod::AutoRelease);
	}
	if (BlastShake)
	{
		UGameplayStatics::PlayWorldCameraShake(this, BlastShake, Origin, 0.0f, Kind == EKochThrowableKind::Frag ? 2500.0f : 900.0f, 1.0f);
	}

	// the whole site hears it
	APawn* Thrower = GetInstigator();
	MakeNoise(NoiseLoudness, Thrower, Origin, NoiseRange);
	if (UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(this))
	{
		Alert->RaiseAlert(EKochAlertLevel::Alarm, Origin, Thrower);
	}

	if (Kind == EKochThrowableKind::Frag)
	{
		DetonateFrag(Origin);
	}
	else
	{
		DetonateFlashbang(Origin);
	}

	SetLifeSpan(2.0f);
}

void AKochThrowable::DetonateFrag(const FVector& Origin)
{
	UWorld* World = GetWorld();
	APawn* Thrower = GetInstigator();

	// fragments: walls and cover stop them (visibility channel), so a grenade round a corner is survivable
	UGameplayStatics::ApplyRadialDamageWithFalloff(this, Damage, MinDamage, Origin, InnerRadius, OuterRadius, 1.0f,
		UDamageType::StaticClass(), TArray<AActor*>(), this, Thrower ? Thrower->GetController() : nullptr, ECC_Visibility);

	// the blast throws loose bodies about
	TArray<FOverlapResult> Overlaps;
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	World->OverlapMultiByObjectType(Overlaps, Origin, FQuat::Identity, Objects, FCollisionShape::MakeSphere(InnerRadius * 1.5f),
		FCollisionQueryParams(SCENE_QUERY_STAT(KochBlastPush), false, this));
	int32 Pushed = 0;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		UPrimitiveComponent* Body = Overlap.GetComponent();
		if (Body && Body->IsSimulatingPhysics() && Pushed < KochThrowables::MaxPushedBodies)
		{
			Body->AddRadialImpulse(Origin, InnerRadius * 1.5f, BlastImpulse, ERadialImpulseFalloff::RIF_Linear, true);
			++Pushed;
		}
	}

	if (ScorchDecal)
	{
		FHitResult Ground;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(KochScorch), false, this);
		if (World->LineTraceSingleByChannel(Ground, Origin, Origin - FVector(0.0, 0.0, 120.0), ECC_Visibility, Params))
		{
			UGameplayStatics::SpawnDecalAtLocation(this, ScorchDecal, FVector(40.0f, ScorchRadius, ScorchRadius), Ground.ImpactPoint,
				Ground.ImpactNormal.Rotation(), 60.0f);
		}
	}

	// ears ring if it went off close to the player
	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (RingingSound && Player && FVector::Dist(Player->GetActorLocation(), Origin) < InnerRadius * 1.5f)
	{
		UGameplayStatics::PlaySound2D(this, RingingSound, 0.8f);
	}
}

void AKochThrowable::DetonateFlashbang(const FVector& Origin)
{
	UWorld* World = GetWorld();
	APawn* Thrower = GetInstigator();

	// enemies who can see it go blind; full length if they faced it
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, Origin, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn),
		FCollisionShape::MakeSphere(BlindRadius), FCollisionQueryParams(SCENE_QUERY_STAT(KochFlash), false, this));
	TSet<AShooterNPC*> Blinded;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AShooterNPC* Enemy = Cast<AShooterNPC>(Overlap.GetActor());
		if (!Enemy || Enemy->IsDead() || Blinded.Contains(Enemy))
		{
			continue;
		}
		const FVector Eyes = Enemy->GetPawnViewLocation();
		if (!HasLineOfSight(Origin, Eyes, Enemy))
		{
			continue;
		}
		Blinded.Add(Enemy);
		const float Facing = FVector::DotProduct(Enemy->GetActorForwardVector(), (Origin - Eyes).GetSafeNormal());
		const float Closeness = 1.0f - 0.5f * FVector::Dist(Origin, Eyes) / BlindRadius;
		if (UKochStatusComponent* Status = Enemy->GetStatusComponent())
		{
			Status->Blind(BlindDuration * Closeness * (Facing > 0.0f ? 1.0f : 0.5f), Thrower);
		}
	}

	// the player too: a white-out that fades, stronger when looking at it
	APlayerController* Controller = UGameplayStatics::GetPlayerController(this, 0);
	APawn* Player = Controller ? Controller->GetPawn() : nullptr;
	if (!Player || !Controller->PlayerCameraManager)
	{
		return;
	}
	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const float Distance = FVector::Dist(ViewLocation, Origin);
	if (Distance > BlindRadius || !HasLineOfSight(Origin, ViewLocation, Player))
	{
		return;
	}
	const float Facing = FVector::DotProduct(ViewRotation.Vector(), (Origin - ViewLocation).GetSafeNormal());
	const float Strength = FMath::Clamp(1.0f - Distance / BlindRadius, 0.0f, 1.0f) * (Facing > 0.3f ? 1.0f : 0.35f);
	if (Strength <= 0.05f)
	{
		return;
	}
	Controller->PlayerCameraManager->StartCameraFade(FMath::Min(1.0f, Strength * 1.4f), 0.0f, PlayerWhiteOut * Strength,
		FLinearColor::White, true, false);
	if (RingingSound)
	{
		UGameplayStatics::PlaySound2D(this, RingingSound, Strength);
	}
}

void AKochThrowable::EndLight()
{
	BlastLight->SetVisibility(false);
}
