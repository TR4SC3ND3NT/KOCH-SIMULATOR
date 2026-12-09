// See KochK9.h.

#include "AI/KochK9.h"
#include "AI/KochNavigation.h"
#include "Combat/KochCombatTypes.h"
#include "Combat/KochDamageTypes.h"
#include "Combat/KochKillFeedSubsystem.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr double KochK9RepathInterval = 0.3; // s
	constexpr float KochK9CorpseLife = 8.0f;     // s
}

AKochK9::AKochK9()
{
	PrimaryActorTick.bCanEverTick = true;
	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	GetCapsuleComponent()->InitCapsuleSize(35.0f, 40.0f);
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = RunSpeed;
	Move->bOrientRotationToMovement = true;
	Move->RotationRate = FRotator(0.0, 720.0, 0.0);
	bUseControllerRotationYaw = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	// Placeholder body: a slab torso and a head (cm). Bullets and traces hit these, the capsule moves.
	const auto SetupPart = [this](UStaticMeshComponent* Part, UStaticMesh* PartMesh)
	{
		Part->SetupAttachment(GetCapsuleComponent());
		Part->SetStaticMesh(PartMesh);
		Part->SetCollisionProfileName(TEXT("NoCollision"));
		Part->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Part->SetCollisionResponseToAllChannels(ECR_Ignore);
		Part->SetCollisionResponseToChannel(Koch::BulletChannel, ECR_Block);
		Part->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Part->SetCanEverAffectNavigation(false);
	};
	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	SetupPart(BodyMesh, Cube.Object);
	BodyMesh->SetRelativeLocation(FVector(0.0, 0.0, 5.0));
	BodyMesh->SetRelativeScale3D(FVector(0.85, 0.28, 0.32));
	HeadMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeadMesh"));
	SetupPart(HeadMesh, Sphere.Object);
	HeadMesh->SetRelativeLocation(FVector(50.0, 0.0, 25.0));
	HeadMesh->SetRelativeScale3D(FVector(0.32, 0.22, 0.24));
}

void AKochK9::BeginPlay()
{
	Super::BeginPlay();
	Health = MaxHealth;
	GetCharacterMovement()->MaxWalkSpeed = RunSpeed;
	for (UStaticMeshComponent* Part : { BodyMesh.Get(), HeadMesh.Get() })
	{
		if (UMaterialInstanceDynamic* Coat = Part->CreateAndSetMaterialInstanceDynamic(0))
		{
			Coat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.05f, 0.035f, 0.02f)); // dark coat
		}
	}
	KochNavigation::AddInvoker(*this, 2000.0f);
	if (BarkSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, BarkSound, GetActorLocation());
	}
}

void AKochK9::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!IsAlive() || !Player)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const float Distance = FVector::Dist2D(GetActorLocation(), Player->GetActorLocation());

	if (AAIController* Brain = Cast<AAIController>(GetController()); Brain && Now >= NextMoveTime)
	{
		NextMoveTime = Now + KochK9RepathInterval;
		if (Brain->MoveToActor(Player, BiteRange * 0.5f) == EPathFollowingRequestResult::Failed)
		{
			Brain->MoveToActor(Player, BiteRange * 0.5f, true, false); // no navmesh yet: run straight at him
		}
	}

	if (Distance < BiteRange && Now >= NextBiteTime && !Player->ActorHasTag(FName("Dead")))
	{
		NextBiteTime = Now + BiteInterval;
		LaunchCharacter((Player->GetActorLocation() - GetActorLocation()).GetSafeNormal2D() * 300.0 + FVector(0.0, 0.0, 150.0), true, true);
		UGameplayStatics::ApplyDamage(Player, BiteDamage, GetController(), this, UKochMeleeDamageType::StaticClass());
		if (BiteSound)
		{
			UGameplayStatics::PlaySoundAtLocation(this, BiteSound, GetActorLocation());
		}
	}

	// Running gait: the placeholder body bobs and pitches with speed.
	const float Speed = GetVelocity().Size2D();
	BobPhase += DeltaSeconds * Speed * 0.03f;
	const float Bob = FMath::Sin(BobPhase) * FMath::Min(Speed / RunSpeed, 1.0f);
	BodyMesh->SetRelativeLocationAndRotation(FVector(0.0, 0.0, 5.0 + Bob * 6.0), FRotator(Bob * 6.0, 0.0, 0.0));
}

float AKochK9::TakeDamage(float Damage, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (!IsAlive() || Damage <= 0.0f)
	{
		return 0.0f;
	}
	Health -= Damage;
	if (!IsAlive())
	{
		UKochKillFeedSubsystem::ReportDeath(this, DamageEvent, EventInstigator, DamageCauser);
		Die();
	}
	return Damage;
}

void AKochK9::Die()
{
	SetActorTickEnabled(false);
	if (AController* Brain = GetController())
	{
		Brain->UnPossess();
		Brain->Destroy();
	}
	GetCharacterMovement()->DisableMovement();
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// The body drops and tumbles.
	for (UStaticMeshComponent* Part : { BodyMesh.Get(), HeadMesh.Get() })
	{
		Part->SetCollisionProfileName(TEXT("PhysicsActor"));
		Part->SetSimulatePhysics(true);
	}
	SetLifeSpan(KochK9CorpseLife);
}
