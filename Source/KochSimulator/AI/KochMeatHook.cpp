// See KochMeatHook.h.

#include "KochMeatHook.h"
#include "KochSimulator.h"
#include "KochSimulatorCharacter.h"
#include "CollisionQueryParams.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float HookRadius = 35.0f;      // cm; sweep radius of the hook head
	constexpr float ReturnSpeedScale = 1.5f;
	constexpr float ChainThickness = 0.05f;  // scale of the 100 cm engine cylinder
}

AKochMeatHook::AKochMeatHook()
{
	PrimaryActorTick.bCanEverTick = true;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Head = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Head"));
	Head->SetupAttachment(RootComponent);
	Head->SetStaticMesh(Cone.Object);
	Head->SetRelativeRotation(FRotator(-90.0f, 0.0f, 0.0f)); // cone tip along +X
	Head->SetRelativeScale3D(FVector(0.35f, 0.35f, 0.5f));
	Head->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	Chain = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Chain"));
	Chain->SetupAttachment(RootComponent);
	Chain->SetStaticMesh(Cylinder.Object);
	Chain->SetUsingAbsoluteLocation(true);
	Chain->SetUsingAbsoluteRotation(true);
	Chain->SetUsingAbsoluteScale(true);
	Chain->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

FVector AKochMeatHook::HandOffset(const AActor& Thrower)
{
	return Thrower.GetActorForwardVector() * 60.0f + Thrower.GetActorRightVector() * 45.0f + FVector(0.0, 0.0, 20.0);
}

void AKochMeatHook::Launch(ACharacter* InThrower, const FVector& Direction, float InSpeed, float InRange)
{
	Thrower = InThrower;
	FlightDirection = Direction.GetSafeNormal();
	Speed = InSpeed;
	Range = InRange;
	SetActorRotation(FlightDirection.Rotation());
	UpdateChain();
}

void AKochMeatHook::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ReleaseVictim(false);
	Super::EndPlay(EndPlayReason);
}

void AKochMeatHook::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const ACharacter* Holder = Thrower.Get();
	if (!Holder)
	{
		Destroy();
		return;
	}

	switch (State)
	{
	case EState::Flying:
		UpdateFlight(DeltaSeconds);
		break;
	case EState::Pulling:
		UpdatePull(DeltaSeconds);
		break;
	case EState::Returning:
	{
		const FVector Hand = Holder->GetActorLocation() + HandOffset(*Holder);
		const FVector Next = FMath::VInterpConstantTo(GetActorLocation(), Hand, DeltaSeconds, Speed * ReturnSpeedScale);
		SetActorLocation(Next);
		if (FVector::DistSquared(Next, Hand) < FMath::Square(HookRadius))
		{
			Destroy();
			return;
		}
		break;
	}
	}
	UpdateChain();
}

void AKochMeatHook::UpdateFlight(float DeltaSeconds)
{
	const FVector From = GetActorLocation();
	const float Step = FMath::Min(Speed * DeltaSeconds, Range - Travelled);
	const FVector To = From + FlightDirection * Step;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochMeatHook), false, this);
	Params.AddIgnoredActor(Thrower.Get());
	FHitResult Hit;
	if (GetWorld()->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_WorldDynamic, FCollisionShape::MakeSphere(HookRadius), Params))
	{
		SetActorLocation(Hit.Location);
		ACharacter* Character = Cast<ACharacter>(Hit.GetActor());
		if (Character && Character->IsPlayerControlled() && !Character->ActorHasTag(FName("Dead")))
		{
			Victim = Character;
			State = EState::Pulling;
			Character->GetCharacterMovement()->StopMovementImmediately();
			Character->GetCharacterMovement()->SetMovementMode(MOVE_Flying); // no gravity or walking while dragged
			UE_LOG(LogKochSimulator, Log, TEXT("Meat hook caught %s"), *GetNameSafe(Character));
		}
		else
		{
			State = EState::Returning;
		}
		return;
	}

	SetActorLocation(To);
	Travelled += Step;
	if (Travelled >= Range - UE_KINDA_SMALL_NUMBER)
	{
		State = EState::Returning;
	}
}

void AKochMeatHook::UpdatePull(float DeltaSeconds)
{
	ACharacter* Caught = Victim.Get();
	const ACharacter* Puller = Thrower.Get();
	if (!Caught || !Puller || Caught->ActorHasTag(FName("Dead")))
	{
		ReleaseVictim(false);
		State = EState::Returning;
		return;
	}

	PullTime += DeltaSeconds;
	const FVector From = Caught->GetActorLocation();
	const FVector Away = (From - Puller->GetActorLocation()).GetSafeNormal2D();
	const FVector Goal = Puller->GetActorLocation() + Away * PullStopDistance;
	FHitResult Hit;
	Caught->SetActorLocation(FMath::VInterpConstantTo(From, Goal, DeltaSeconds, PullSpeed), true, &Hit);
	SetActorLocation(Caught->GetActorLocation());

	if (Hit.bBlockingHit || PullTime >= MaxPullTime || FVector::Dist2D(Caught->GetActorLocation(), Goal) < 15.0f)
	{
		ReleaseVictim(true);
		State = EState::Returning;
	}
}

void AKochMeatHook::ReleaseVictim(bool bApplySlow)
{
	ACharacter* Caught = Victim.Get();
	Victim.Reset();
	if (!Caught || Caught->ActorHasTag(FName("Dead")))
	{
		return; // the death code already disabled movement
	}
	Caught->GetCharacterMovement()->SetMovementMode(MOVE_Falling); // lands back into walking
	if (AKochSimulatorCharacter* Player = Cast<AKochSimulatorCharacter>(Caught); bApplySlow && Player)
	{
		Player->ApplySlow(SlowScale, SlowDuration);
	}
}

void AKochMeatHook::UpdateChain()
{
	const ACharacter* Puller = Thrower.Get();
	if (!Puller)
	{
		return;
	}
	const FVector Hand = Puller->GetActorLocation() + HandOffset(*Puller);
	const FVector Span = GetActorLocation() - Hand;
	Chain->SetWorldLocation(Hand + Span * 0.5);
	Chain->SetWorldRotation(FRotationMatrix::MakeFromZ(Span.GetSafeNormal()).Rotator());
	Chain->SetWorldScale3D(FVector(ChainThickness, ChainThickness, Span.Size() / 100.0));
}
