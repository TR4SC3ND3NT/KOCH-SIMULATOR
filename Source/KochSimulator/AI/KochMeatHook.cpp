// See KochMeatHook.h.

#include "KochMeatHook.h"
#include "KochSimulator.h"
#include "KochSimulatorCharacter.h"
#include "CollisionQueryParams.h"
#include "Components/InstancedStaticMeshComponent.h"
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
	constexpr float LinkPitch = 11.5f;       // cm between links (SM_ChainLink is 15.6 long, so they interlock)
	constexpr float HookRing = -42.0f;       // cm along the hook: its ring, where the chain holds it
	constexpr float HookRingHeight = 14.0f;
	constexpr float ChainSag = 0.05f;        // middle of the chain hangs this fraction of its length
}

AKochMeatHook::AKochMeatHook()
{
	PrimaryActorTick.bCanEverTick = true;

	// both made by Scripts/Unreal/ai/setup_meat_hook.py
	static ConstructorHelpers::FObjectFinder<UStaticMesh> HookMesh(TEXT("/Game/KochSimulator/Characters/Specials/Hook/SM_MeatHook.SM_MeatHook"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> LinkMesh(TEXT("/Game/KochSimulator/Characters/Specials/Hook/SM_ChainLink.SM_ChainLink"));

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Head = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Head"));
	Head->SetupAttachment(RootComponent);
	Head->SetStaticMesh(HookMesh.Object); // flies along +X, the point curling back
	Head->SetRelativeRotation(FRotator(0.0f, 0.0f, 60.0f)); // rolled: the player ahead sees the bend, not its edge
	Head->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	Chain = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Chain"));
	Chain->SetupAttachment(RootComponent);
	Chain->SetStaticMesh(LinkMesh.Object);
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
	const FVector Ring = Head->GetComponentTransform().TransformPosition(FVector(HookRing, 0.0, HookRingHeight));
	const FVector Span = (bHasChainEnd ? ChainEnd : Puller->GetActorLocation() + HandOffset(*Puller)) - Ring;
	const double Length = Span.Size();
	const int32 Count = Length > LinkPitch ? FMath::CeilToInt32(Length / LinkPitch) : 0;
	const FVector Along = Span.GetSafeNormal();
	const double Sag = State == EState::Pulling ? 0.0 : Length * ChainSag; // taut while it drags

	// from the hook back to the wrist, every other link turned a quarter; links only grow in number, spare ones have no size
	const int32 Old = Chain->GetInstanceCount();
	Links.SetNum(FMath::Max(Count, Old), EAllowShrinking::No);
	for (int32 Index = 0; Index < Links.Num(); ++Index)
	{
		const double At = Count > 0 ? FMath::Min(1.0, Index * LinkPitch / Length) : 0.0;
		const FVector Slope = Along - FVector::UpVector * (Length > 1.0 ? 4.0 * Sag / Length * (1.0 - 2.0 * At) : 0.0);
		const FQuat Turn = FRotationMatrix::MakeFromX(Slope).ToQuat() * FQuat(FVector::XAxisVector, Index % 2 ? UE_HALF_PI : 0.0);
		Links[Index] = FTransform(Turn, Ring + Span * At - FVector::UpVector * (4.0 * Sag * At * (1.0 - At)), Index < Count ? FVector::OneVector : FVector::ZeroVector);
	}
	if (Old > 0)
	{
		Chain->BatchUpdateInstancesTransforms(0, TArrayView<const FTransform>(Links.GetData(), Old), true, true);
	}
	for (int32 Index = Old; Index < Links.Num(); ++Index)
	{
		Chain->AddInstance(Links[Index], true);
	}
}
