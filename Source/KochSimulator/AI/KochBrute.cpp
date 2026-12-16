// See KochBrute.h.

#include "AI/KochBrute.h"
#include "AI/KochAwarenessComponent.h"
#include "AI/KochDifficultySubsystem.h"
#include "AI/KochPopulationSubsystem.h"
#include "AI/KochZombieAnimInstance.h"
#include "AI/KochZombieComponent.h"
#include "Combat/KochDamageTypes.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "Player/KochHurtFeedbackComponent.h"
#include "AIController.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	constexpr float GiantSweepRange = 330.0f;     // cm
	constexpr float GiantSweepReach = 380.0f;
	constexpr float GiantSlamRange = 620.0f;
	constexpr float GiantSlamRadius = 400.0f;     // around the fists
	constexpr float GiantSlamForward = 190.0f;
	constexpr float GiantSlamLength = 1.9f;       // s at rate 1, the hit at 1.02
	constexpr float GiantChargeMin = 750.0f;
	constexpr float GiantChargeMax = 2600.0f;
	constexpr double GiantChargeTime = 2.6;       // s at most
	constexpr float GiantStride = 150.0f;         // cm per heavy step
	constexpr float GiantRageAt = 0.5f;           // health share
	constexpr float GiantCapsuleHeight = 236.0f;  // cm, standing
	constexpr double GiantSceneRoar = 3.6;        // s into his introduction scene
}

AKochBrute::AKochBrute()
{
	PrimaryActorTick.bCanEverTick = true;
	DisplayName = NSLOCTEXT("KochBrute", "Name", "The Giant");
	BodyScale = Size;
}

void AKochBrute::BeginPlay()
{
	BodyScale = Size;
	Super::BeginPlay();
	SetStaffMode(nullptr, WalkSpeed); // bare hands
	// the corridor's beams hang at 2.66 m: a capsule of his full height would catch on them, the bent head passes
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	const float Low = GiantCapsuleHeight * 0.5f / FMath::Max(0.1f, static_cast<float>(GetActorScale3D().Z));
	if (const float Cut = Capsule->GetUnscaledCapsuleHalfHeight() - Low; Cut > 0.0f)
	{
		Capsule->SetCapsuleHalfHeight(Low);
		GetMesh()->AddRelativeLocation(FVector(0.0, 0.0, Cut));
		AddActorWorldOffset(FVector(0.0, 0.0, -Cut * GetActorScale3D().Z + 2.0));
	}
	Anim = UKochZombieComponent::SetUpBody(*GetMesh());
	if (UKochZombieComponent* Infection = FindComponentByClass<UKochZombieComponent>())
	{
		Infection->TintSkin(FLinearColor(0.14f, 0.36f, 0.10f)); // old, dark flesh
		Infection->ThinHair(1.0f);
	}
	if (Anim)
	{
		FKochZombiePosture Posture;
		Posture.Hunch = 20.0f;
		Posture.HeadHang = -12.0f;
		Posture.HeadTilt = 5.0f;
		Posture.Reach = 12.0f;
		Posture.ReachSplit = 4.0f;
		Posture.Sway = 9.0f;
		Posture.Limp = 0.07f;
		Anim->Posture = Posture;
	}
	const FString Folder = TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/");
	SweepClip = LoadObject<UAnimSequenceBase>(nullptr, *(Folder + TEXT("MM_Attack_01.MM_Attack_01")));
	SweepBackClip = LoadObject<UAnimSequenceBase>(nullptr, *(Folder + TEXT("MM_Attack_02.MM_Attack_02")));
	GetAwareness()->SetPassive(true); // the loop below decides
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = true;
	Movement->bUseControllerDesiredRotation = false;
	Movement->RotationRate = FRotator(0.0, 150.0, 0.0);
	Movement->Mass = 400.0f;
	bUseControllerRotationYaw = false;
	const double Now = GetWorld()->GetTimeSeconds();
	Arrived = Now;
	NextAttack = Now + 1.0;
	NextCharge = Now + 7.0;
}

void AKochBrute::PlayGiantSound(const TCHAR* Name, float Volume, float Pitch) const
{
	const FString Path = FString(TEXT("/Game/KochSimulator/Audio/Zombies/")) + Name + TEXT(".") + Name;
	if (USoundBase* Sound = LoadObject<USoundBase>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, GetActorLocation(), Volume, Pitch, 0.0f, SoundAttenuation);
	}
}

void AKochBrute::Shake(float Degrees, float MaxDistance) const
{
	APawn* Player = GetPlayer();
	const float Distance = Player ? static_cast<float>(FVector::Dist(Player->GetActorLocation(), GetActorLocation())) : MaxDistance;
	if (Distance >= MaxDistance)
	{
		return;
	}
	if (UKochHurtFeedbackComponent* Feedback = UKochHurtFeedbackComponent::FindOrAdd(Cast<ACharacter>(Player)))
	{
		const float Strength = Degrees * (1.0f - Distance / MaxDistance);
		Feedback->AddViewPunch(FRotator(-Strength, FMath::FRandRange(-0.4f, 0.4f) * Strength, 0.0f));
	}
}

void AKochBrute::FaceTowards(const FVector& Point)
{
	SetActorRotation(FRotator(0.0, (Point - GetActorLocation()).Rotation().Yaw, 0.0));
}

void AKochBrute::Begin(EMove NewMove, float Seconds)
{
	Move = NewMove;
	MoveUntil = GetWorld()->GetTimeSeconds() + Seconds;
}

void AKochBrute::Strike(APawn& Player, const FVector& ByDifficulty, float Push, float Up)
{
	if (UKochPopulationSubsystem::IsPlayerShielded(this))
	{
		return;
	}
	const int32 Level = FMath::Clamp(static_cast<int32>(UKochDifficultySubsystem::GetCurrent(this)), 0, 2);
	const FVector Away = (Player.GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	const FHitResult Hit(&Player, nullptr, Player.GetActorLocation(), -Away);
	UGameplayStatics::ApplyPointDamage(&Player, static_cast<float>(ByDifficulty[Level]), Away, Hit, GetController(), this, UKochMeleeDamageType::StaticClass());
	if (ACharacter* Victim = Cast<ACharacter>(&Player))
	{
		Victim->LaunchCharacter(Away * Push + FVector(0.0, 0.0, Up), true, true);
	}
}

void AKochBrute::Think()
{
	APawn* Player = GetPlayer();
	AAIController* Brain = Cast<AAIController>(GetController());
	const double Now = GetWorld()->GetTimeSeconds();
	if (!Player || !Brain || UKochCinematicSubsystem::IsCinematicPlaying(this))
	{
		if (Brain)
		{
			Brain->StopMovement();
		}
		if (!bMet && Player && Now - Arrived > GiantSceneRoar)
		{
			bMet = true;
			StartRoar(); // in his introduction, for the camera
		}
		return;
	}
	if (!bMet)
	{
		bMet = true;
		StartRoar(); // he announces himself
		return;
	}
	if (Move == EMove::Charge)
	{
		return; // Tick runs it
	}
	if (Move != EMove::Stalk)
	{
		if (Now < MoveUntil)
		{
			return;
		}
		if (Move == EMove::ChargeWindup)
		{
			ChargeDirection = (Player->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
			SetActorRotation(ChargeDirection.Rotation());
			bChargeHit = false;
			ChargeStarted = Now;
			GetCharacterMovement()->MaxWalkSpeed = ChargeSpeed;
			GetCharacterMovement()->MaxAcceleration = 3500.0f;
			Begin(EMove::Charge, static_cast<float>(GiantChargeTime));
			return;
		}
		Begin(EMove::Stalk, 0.0f);
	}
	if (!bRaging && GetHealthShare() < GiantRageAt)
	{
		bRaging = true;
		StartRoar();
		return;
	}
	const float Distance = static_cast<float>(FVector::Dist2D(GetActorLocation(), Player->GetActorLocation()));
	const bool bSees = CanSee(*Player, 4000.0f);
	if (Now >= NextAttack && bSees)
	{
		if (Distance < GiantSweepRange)
		{
			// behind or beside him he slams instead: hugging his back is not safe for long
			const FVector To = (Player->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
			if (FVector::DotProduct(To, GetActorForwardVector()) > 0.2 && FMath::FRand() < 0.7f)
			{
				StartSweep(*Player);
			}
			else
			{
				StartSlam(*Player);
			}
			return;
		}
		if (Distance < GiantSlamRange && FMath::FRand() < 0.6f)
		{
			StartSlam(*Player);
			return;
		}
		if (Now >= NextCharge && Distance > GiantChargeMin && Distance < GiantChargeMax)
		{
			StartCharge(*Player);
			return;
		}
	}
	MoveTowards(Player->GetActorLocation(), bRaging ? RageSpeed : WalkSpeed);
}

void AKochBrute::StartSweep(const APawn& Player)
{
	if (AAIController* Brain = Cast<AAIController>(GetController()))
	{
		Brain->StopMovement();
	}
	FaceTowards(Player.GetActorLocation());
	const float Rate = bRaging ? 0.85f : 0.62f;
	if (Anim)
	{
		Anim->PlayClip(SweepClip, Rate, 0.2f, 0.3f, 1.0f / Rate);
	}
	PlayGiantSound(TEXT("A_Brute_Grunt"), 1.0f);
	GetWorldTimerManager().SetTimer(StrikeTimer, this, &AKochBrute::LandSweep, 0.42f / Rate, false);
	const bool bTwice = bRaging || FMath::FRand() < 0.45f;
	const float First = 0.95f / Rate;
	if (bTwice)
	{
		GetWorldTimerManager().SetTimer(SecondStrikeTimer, FTimerDelegate::CreateWeakLambda(this, [this, Rate]()
		{
			if (!IsAlive())
			{
				return;
			}
			if (const APawn* Prey = GetPlayer())
			{
				FaceTowards(Prey->GetActorLocation());
			}
			if (Anim)
			{
				Anim->PlayClip(SweepBackClip, Rate, 0.15f, 0.35f, 1.0f / Rate);
			}
			GetWorldTimerManager().SetTimer(StrikeTimer, this, &AKochBrute::LandSweep, 0.42f / Rate, false);
		}), First, false);
	}
	NextAttack = GetWorld()->GetTimeSeconds() + (bTwice ? 2.0f : 1.0f) * First + (bRaging ? 0.7 : 1.3);
	Begin(EMove::Sweep, (bTwice ? 2.0f : 1.0f) * First + 0.5f);
}

void AKochBrute::LandSweep()
{
	APawn* Player = GetPlayer();
	if (!IsAlive() || !Player)
	{
		return;
	}
	PlayGiantSound(TEXT("A_Brute_Swing"), 0.9f);
	const FVector To = Player->GetActorLocation() - GetActorLocation();
	if (To.Size2D() < GiantSweepReach && FVector::DotProduct(To.GetSafeNormal2D(), GetActorForwardVector()) > 0.25)
	{
		Strike(*Player, SweepDamage, 620.0f, 180.0f);
	}
}

void AKochBrute::StartSlam(const APawn& Player)
{
	if (AAIController* Brain = Cast<AAIController>(GetController()))
	{
		Brain->StopMovement();
	}
	FaceTowards(Player.GetActorLocation());
	const float Rate = bRaging ? 0.95f : 0.72f;
	if (Anim)
	{
		Anim->StartClaw(true, true, GiantSlamLength / Rate, 1.02f / GiantSlamLength, 1.5f); // both fists, from over his head
	}
	PlayGiantSound(TEXT("A_Brute_Grunt"), 1.0f, 0.85f);
	GetWorldTimerManager().SetTimer(StrikeTimer, this, &AKochBrute::LandSlam, 1.02f / Rate, false);
	const float Length = GiantSlamLength / Rate;
	NextAttack = GetWorld()->GetTimeSeconds() + Length + (bRaging ? 0.9 : 1.7);
	Begin(EMove::Slam, Length + (bRaging ? 0.3f : 0.8f)); // open afterwards
}

void AKochBrute::LandSlam()
{
	if (!IsAlive())
	{
		return;
	}
	const FVector Fists = GetActorLocation() + GetActorForwardVector() * GiantSlamForward - FVector(0.0, 0.0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	PlayGiantSound(TEXT("A_Brute_Slam"), 1.0f);
	Shake(9.0f, 2200.0f);
	if (UNiagaraSystem* Dust = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/KochSimulator/Combat/FX/NS_KochImpact_DustBrick.NS_KochImpact_DustBrick")))
	{
		for (int32 Ring = 0; Ring < 8; ++Ring)
		{
			const FVector Around = FRotator(0.0, Ring * 45.0, 0.0).Vector();
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Dust, Fists + Around * 140.0 + FVector(0.0, 0.0, 8.0), (Around + FVector(0.0, 0.0, 1.0)).Rotation(),
				FVector(2.5), true, true, ENCPoolMethod::AutoRelease);
		}
	}
	APawn* Player = GetPlayer();
	if (Player && FVector::Dist2D(Player->GetActorLocation(), Fists) < GiantSlamRadius && FMath::Abs(Player->GetActorLocation().Z - GetActorLocation().Z) < 180.0)
	{
		Strike(*Player, SlamDamage, 520.0f, 380.0f);
	}
}

void AKochBrute::StartCharge(const APawn& Player)
{
	if (AAIController* Brain = Cast<AAIController>(GetController()))
	{
		Brain->StopMovement();
	}
	FaceTowards(Player.GetActorLocation());
	if (Anim)
	{
		Anim->StartScream(0.9f);
	}
	PlayGiantSound(TEXT("A_Brute_Roar"), 0.9f, 1.15f);
	NextCharge = GetWorld()->GetTimeSeconds() + (bRaging ? 8.0 : 13.0);
	Begin(EMove::ChargeWindup, 1.0f);
}

void AKochBrute::StartRoar()
{
	if (AAIController* Brain = Cast<AAIController>(GetController()))
	{
		Brain->StopMovement();
	}
	if (const APawn* Player = GetPlayer())
	{
		FaceTowards(Player->GetActorLocation());
	}
	if (Anim)
	{
		Anim->StartScream(2.2f);
	}
	PlayGiantSound(TEXT("A_Brute_Roar"), 1.0f, bRaging ? 0.9f : 1.0f);
	Shake(5.0f, 3500.0f);
	NextAttack = GetWorld()->GetTimeSeconds() + 2.6;
	Begin(EMove::Roar, 2.5f);
}

void AKochBrute::EndCharge(bool bWall)
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->MaxWalkSpeed = WalkSpeed;
	Movement->MaxAcceleration = 1200.0f;
	Movement->StopMovementImmediately();
	if (bWall)
	{
		// the window the side-step earns
		PlayGiantSound(TEXT("A_Brute_Slam"), 0.9f, 1.2f);
		Shake(6.0f, 2000.0f);
		if (Anim)
		{
			Anim->AddFlinch(-ChargeDirection, 34.0f);
		}
	}
	const float Open = bWall ? 2.4f : 0.9f;
	NextAttack = GetWorld()->GetTimeSeconds() + Open + 0.3;
	Begin(EMove::Recover, Open);
}

void AKochBrute::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (const APawn* Player = Anim ? GetPlayer() : nullptr)
	{
		Anim->SetStaring(FVector::Dist2D(Player->GetActorLocation(), GetActorLocation()) < 1500.0);
	}
	if (!IsAlive())
	{
		GetWorldTimerManager().ClearTimer(StrikeTimer);
		GetWorldTimerManager().ClearTimer(SecondStrikeTimer);
		SetActorTickEnabled(false);
		return;
	}
	const float Speed = static_cast<float>(GetVelocity().Size2D());
	StepDistance += Speed * DeltaSeconds;
	if (StepDistance > GiantStride)
	{
		StepDistance = 0.0f;
		PlayGiantSound(TEXT("A_Brute_Step"), 0.8f, FMath::FRandRange(0.92f, 1.08f));
		Shake(1.1f, 1400.0f);
	}
	if (Move != EMove::Charge)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	AddMovementInput(ChargeDirection, 1.0f);
	APawn* Player = GetPlayer();
	if (Player && !bChargeHit)
	{
		const FVector To = Player->GetActorLocation() - GetActorLocation();
		if (To.Size2D() < 190.0 && FVector::DotProduct(To.GetSafeNormal2D(), ChargeDirection) > 0.1)
		{
			bChargeHit = true;
			Strike(*Player, ChargeDamage, 900.0f, 320.0f);
			EndCharge(false);
			return;
		}
	}
	if (Now - ChargeStarted > 0.6 && Speed < ChargeSpeed * 0.3f)
	{
		EndCharge(true);
	}
	else if (Now >= MoveUntil)
	{
		EndCharge(false);
	}
}
