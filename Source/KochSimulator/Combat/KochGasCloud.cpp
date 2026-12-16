// See KochGasCloud.h. Arc from UGameplayStatics::SuggestProjectileVelocity_CustomArc (engine helper for lobbed throws).

#include "Combat/KochGasCloud.h"
#include "AI/KochPopulationSubsystem.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float KochGasPulse = 0.5f;          // s between damage checks and mist bursts
	constexpr float KochGasArc = 0.55f;           // 0 = flat, 1 = straight up: a high lob over cover
	const TCHAR* KochGasMistPath = TEXT("/Game/KochSimulator/Combat/FX/NS_KochPepperMist.NS_KochPepperMist");
}

////////////////////////////////////////////////////////////////////
// Cloud

AKochGasCloud::AKochGasCloud()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> Mist(KochGasMistPath);
	MistEffect = Mist.Object;
}

void AKochGasCloud::BeginPlay()
{
	Super::BeginPlay();
	EndTime = GetWorld()->GetTimeSeconds() + Duration;
	if (HissSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, HissSound, GetActorLocation());
	}
	Pulse();
	GetWorldTimerManager().SetTimer(PulseTimer, this, &AKochGasCloud::Pulse, KochGasPulse, true);
	SetLifeSpan(Duration + 0.5f);
}

void AKochGasCloud::Pulse()
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now >= EndTime)
	{
		GetWorldTimerManager().ClearTimer(PulseTimer);
		return;
	}
	// the mist: two puffs per pulse at random spots inside, near the ground
	if (MistEffect)
	{
		for (int32 i = 0; i < 2; ++i)
		{
			const FVector2D Offset = FMath::RandPointInCircle(Radius * 0.8f);
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, MistEffect, GetActorLocation() + FVector(Offset.X, Offset.Y, 40.0),
				FRotator(FMath::FRandRange(-10.0f, 30.0f), FMath::FRandRange(0.0f, 360.0f), 0.0f));
		}
	}
	// only the player chokes: one distance check, no overlap component to keep up
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (Player && !UKochPopulationSubsystem::IsPlayerShielded(this) && FVector::Dist(Player->GetActorLocation(), GetActorLocation()) < Radius
		&& FMath::Abs(Player->GetActorLocation().Z - GetActorLocation().Z) < 250.0f)
	{
		UGameplayStatics::ApplyDamage(Player, DamagePerSecond * KochGasPulse, GetInstigatorController(), this, UDamageType::StaticClass());
	}
}

////////////////////////////////////////////////////////////////////
// Grenade

AKochGasGrenade::AKochGasGrenade()
{
	PrimaryActorTick.bCanEverTick = false;
	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(6.0f);
	Collision->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Collision->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore); // it bursts where it lands, not on people
	Collision->SetCanEverAffectNavigation(false);
	RootComponent = Collision;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Can(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Collision);
	Mesh->SetStaticMesh(Can.Object);
	Mesh->SetRelativeScale3D(FVector(0.06, 0.06, 0.13)); // ~6 x 13 cm canister
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->bAutoActivate = false;
	Movement->bShouldBounce = true;
	Movement->Bounciness = 0.25f;
	Movement->Friction = 0.6f;
	Movement->bRotationFollowsVelocity = true;

	CloudClass = AKochGasCloud::StaticClass();
}

void AKochGasGrenade::BeginPlay()
{
	Super::BeginPlay();
	Movement->OnProjectileStop.AddDynamic(this, &AKochGasGrenade::HandleStop);
	GetWorldTimerManager().SetTimer(FuseTimer, this, &AKochGasGrenade::Burst, Fuse, false);
}

bool AKochGasGrenade::LaunchAt(const FVector& Target)
{
	FVector Velocity;
	if (!UGameplayStatics::SuggestProjectileVelocity_CustomArc(this, Velocity, GetActorLocation(), Target, 0.0f, KochGasArc))
	{
		return false;
	}
	Movement->Velocity = Velocity;
	Movement->Activate(true);
	return true;
}

void AKochGasGrenade::HandleStop(const FHitResult& ImpactResult)
{
	Burst();
}

void AKochGasGrenade::Burst()
{
	if (bBurst)
	{
		return;
	}
	bBurst = true;
	GetWorldTimerManager().ClearTimer(FuseTimer);
	if (CloudClass)
	{
		FActorSpawnParameters Params;
		Params.Instigator = GetInstigator();
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		GetWorld()->SpawnActor<AKochGasCloud>(CloudClass, GetActorLocation(), FRotator::ZeroRotator, Params);
	}
	Destroy();
}
