// See KochGunFx.h.

#include "Weapons/KochGunFx.h"
#include "CollisionQueryParams.h"
#include "Components/MaterialBillboardComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"
#include "TimerManager.h"

namespace KochGunFx
{
	const FName StartTimeParam(TEXT("StartTime"));
}

// ---------------------------------------------------------------- tracers

bool UKochGunFxSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UKochGunFxSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UKochGunFxSubsystem, STATGROUP_Tickables);
}

void UKochGunFxSubsystem::RegisterDefaults(const FKochGunEffects& Effects)
{
	if (!bHasDefaults)
	{
		Defaults = Effects;
		bHasDefaults = true;
	}
}

UStaticMeshComponent* UKochGunFxSubsystem::AcquireTracer(int32& OutIndex)
{
	UWorld* World = GetWorld();
	if (!PoolOwner)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		PoolOwner = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
		if (!PoolOwner)
		{
			return nullptr;
		}
		PoolOwner->SetRootComponent(NewObject<USceneComponent>(PoolOwner, TEXT("Root")));
		PoolOwner->GetRootComponent()->RegisterComponent();
	}

	// a free one, else a new one up to the cap, else the oldest in flight
	for (int32 Index = 0; Index < States.Num(); ++Index)
	{
		if (!States[Index].bActive)
		{
			OutIndex = Index;
			return Pool[Index];
		}
	}
	if (Pool.Num() < MaxTracers)
	{
		UStaticMeshComponent* Streak = NewObject<UStaticMeshComponent>(PoolOwner);
		Streak->SetMobility(EComponentMobility::Movable);
		Streak->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Streak->SetCastShadow(false);
		Streak->SetGenerateOverlapEvents(false);
		// unattached, placed in world space every frame (as the gore gibs are); hidden with bHiddenInGame
		Streak->SetHiddenInGame(true);
		Streak->RegisterComponent();
		OutIndex = Pool.Add(Streak);
		States.AddDefaulted();
		return Streak;
	}
	OutIndex = NextTracer % Pool.Num();
	NextTracer = OutIndex + 1;
	if (States[OutIndex].bActive)
	{
		--ActiveTracers;
	}
	return Pool[OutIndex];
}

UMaterialInterface* UKochGunFxSubsystem::GetStreakMaterial(UMaterialInterface* DataTracer)
{
	// the data's additive tracer material is never drawn in this project; the solid unlit one (setup_gore.py) is. Loaded once.
	if (!bStreakLoaded)
	{
		bStreakLoaded = true;
		const FSoftObjectPath Path(TEXT("/Game/KochSimulator/Combat/FX/M_KochTracerSolid.M_KochTracerSolid"));
		if (FPackageName::DoesPackageExist(Path.GetLongPackageName()))
		{
			SolidStreak = Cast<UMaterialInterface>(Path.TryLoad());
		}
	}
	return SolidStreak ? SolidStreak.Get() : DataTracer;
}

void UKochGunFxSubsystem::SpawnTracer(const FKochGunEffects& Effects, const FVector& Start, const FVector& Direction, float Speed, const AActor* Shooter)
{
	UWorld* World = GetWorld();
	if (!World || !Effects.Tracer || !Effects.TracerMesh || Speed <= 0.0f)
	{
		return;
	}

	// the streak ends where the round does: one trace now, nothing per frame
	const FVector Unit = Direction.GetSafeNormal();
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochTracer), false, Shooter);
	const double Distance = World->LineTraceSingleByChannel(Hit, Start, Start + Unit * MaxTracerRange, ECC_Visibility, Params)
		? Hit.Distance : MaxTracerRange;
	if (Distance < 100.0)
	{
		return;
	}

	int32 Index = INDEX_NONE;
	UStaticMeshComponent* Streak = AcquireTracer(Index);
	if (!Streak)
	{
		return;
	}
	Streak->SetStaticMesh(Effects.TracerMesh);
	Streak->SetMaterial(0, GetStreakMaterial(Effects.Tracer));

	FTracerState& State = States[Index];
	State.Start = Start;
	State.Direction = Unit;
	State.Travelled = 0.0;
	State.Distance = Distance;
	State.Speed = FMath::Min(Speed, TracerVisualSpeed);
	State.Length = Effects.TracerLength;
	State.Width = Effects.TracerWidth;
	State.bActive = true;
	++ActiveTracers;
	Streak->SetWorldRotation(FRotationMatrix::MakeFromZ(Unit).Rotator());
	Streak->SetHiddenInGame(true);
}

void UKochGunFxSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const bool bHasCamera = Player && Player->PlayerCameraManager;
	const FVector Camera = bHasCamera ? Player->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;

	for (int32 Index = 0; Index < States.Num(); ++Index)
	{
		FTracerState& State = States[Index];
		if (!State.bActive)
		{
			continue;
		}
		UStaticMeshComponent* Streak = Pool[Index];
		State.Travelled += State.Speed * DeltaTime;

		// a real tracer is a dot smeared by the eye over one frame: the streak covers about half a frame's travel
		const double Length = FMath::Max<double>(State.Length, State.Speed * DeltaTime * 0.5);
		// the head stops where the round does; the tail keeps going until it gets there (clamped to the head, it never did,
		// and every tracer stayed in flight)
		const double Head = FMath::Min(State.Travelled, State.Distance);
		const double Tail = FMath::Clamp(State.Travelled - Length, 0.0, State.Distance);
		if (Tail >= State.Distance - 1.0 || !Streak)
		{
			State.bActive = false;
			--ActiveTracers;
			if (Streak)
			{
				Streak->SetHiddenInGame(true);
			}
			continue;
		}
		const FVector Middle = State.Start + State.Direction * ((Head + Tail) * 0.5);
		const double Width = FMath::Max<double>(FMath::Max(State.Width, TracerMinWidth), bHasCamera ? FVector::Dist(Camera, Middle) * TracerWidthPerDistance : 0.0);
		Streak->SetWorldLocation(Middle);
		Streak->SetWorldScale3D(FVector(Width / 100.0, Width / 100.0, (Head - Tail) / 100.0));
		Streak->SetHiddenInGame(false);
	}
}

// ---------------------------------------------------------------- muzzle

UKochMuzzleFxComponent::UKochMuzzleFxComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UKochMuzzleFxComponent::Setup(USceneComponent* Mesh, FName Socket, const FVector& Offset, bool bFirstPerson, bool bOwnerOnly)
{
	if (!Mesh)
	{
		return;
	}
	AttachToComponent(Mesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Socket);
	SetRelativeLocation(Offset);

	auto MakeSprite = [this, bFirstPerson, bOwnerOnly](const TCHAR* Name)
	{
		UMaterialBillboardComponent* Sprite = NewObject<UMaterialBillboardComponent>(GetOwner(), Name);
		Sprite->SetupAttachment(this);
		Sprite->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Sprite->SetCastShadow(false);
		Sprite->SetVisibility(false);
		Sprite->SetFirstPersonPrimitiveType(bFirstPerson ? EFirstPersonPrimitiveType::FirstPerson : EFirstPersonPrimitiveType::None);
		Sprite->SetOnlyOwnerSee(bOwnerOnly);
		Sprite->RegisterComponent();
		return Sprite;
	};
	if (!Flash)
	{
		Flash = MakeSprite(TEXT("MuzzleFlashSprite"));
	}
	if (!SmokeSprite)
	{
		SmokeSprite = MakeSprite(TEXT("MuzzleSmokeSprite"));
	}
}

void UKochMuzzleFxComponent::OnShot(const FKochGunEffects& Effects, float FlashTime)
{
	if (!Flash || Effects.MuzzleFlashes.Num() == 0 || FlashTime <= 0.0f)
	{
		return;
	}

	// a different shape and size every round: real flashes never repeat
	FMaterialSpriteElement Element;
	Element.Material = Effects.MuzzleFlashes[FMath::RandHelper(Effects.MuzzleFlashes.Num())];
	const float Size = FMath::FRandRange(Effects.MuzzleFlashSize.X, Effects.MuzzleFlashSize.Y);
	Element.BaseSizeX = Size;
	Element.BaseSizeY = Size * FMath::FRandRange(0.8f, 1.2f);
	Element.bSizeIsInScreenSpace = false;
	Flash->SetElements({ Element });
	Flash->SetVisibility(true);

	// the smoke of the previous burst is blown away by the next shot
	HideSmoke();
	GetWorld()->GetTimerManager().SetTimer(FlashTimer, this, &UKochMuzzleFxComponent::HideFlash, FlashTime, false);
}

void UKochMuzzleFxComponent::OnBurstEnd(const FKochGunEffects& Effects, int32 ShotsInBurst)
{
	if (!SmokeSprite || !Effects.Smoke || ShotsInBurst < Effects.SmokeAfterShots)
	{
		return;
	}
	if (!SmokeMaterial || SmokeMaterial->Parent != Effects.Smoke)
	{
		SmokeMaterial = UMaterialInstanceDynamic::Create(Effects.Smoke, this);
	}
	// the material fades and rises by itself from StartTime (material Time node), so nothing ticks here
	SmokeMaterial->SetScalarParameterValue(KochGunFx::StartTimeParam, GetWorld()->GetTimeSeconds());
	FMaterialSpriteElement Element;
	Element.Material = SmokeMaterial;
	Element.BaseSizeX = 16.0f;
	Element.BaseSizeY = 22.0f;
	Element.bSizeIsInScreenSpace = false;
	SmokeSprite->SetElements({ Element });
	SmokeSprite->SetVisibility(true);
	GetWorld()->GetTimerManager().SetTimer(SmokeTimer, this, &UKochMuzzleFxComponent::HideSmoke, SmokeTime, false);
}

void UKochMuzzleFxComponent::HideFlash()
{
	if (Flash)
	{
		Flash->SetVisibility(false);
	}
}

void UKochMuzzleFxComponent::HideSmoke()
{
	if (SmokeSprite)
	{
		SmokeSprite->SetVisibility(false);
	}
	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SmokeTimer);
	}
}
