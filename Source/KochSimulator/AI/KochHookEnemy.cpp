// See KochHookEnemy.h.

#include "KochHookEnemy.h"
#include "Sound/SoundBase.h"
#include "Kismet/GameplayStatics.h"
#include "Combat/KochDamageTypes.h"
#include "AI/KochPopulationSubsystem.h"
#include "KochAwarenessComponent.h"
#include "KochDifficultySubsystem.h"
#include "KochHookAIController.h"
#include "KochMeatHook.h"
#include "KochSimulator.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
	// the chop (AKochHookEnemy::UpdateCleave): seconds, degrees, cm
	constexpr float CleaveDown = 0.14f;
	constexpr float CleaveRecover = 0.55f;
	constexpr float CleaveRaise = 115.0f;      // higher, the blade goes through the corridor ceiling
	constexpr float CleaveLow = 25.0f;
	constexpr float CleaveLean = 13.0f;
	constexpr float CleaveLungeReach = 35.0f;

	constexpr float StrideLength = 160.0f;   // cm per full leg cycle
	constexpr float LegSwing = 28.0f;        // degrees
	constexpr float KneeBend = 35.0f;
	constexpr float ArmSwing = 18.0f;
	constexpr float WindupArm = 140.0f;      // degrees the hook arm rises behind him
	constexpr float ForwardGuess = 0.5f;     // while the player moves: chance to lead them,
	constexpr float CurrentGuess = 0.3f;     // to aim where they are now; otherwise he expects them to turn back
	constexpr float BackLeadScale = 0.6f;
	constexpr float MovingSpeed = 100.0f;    // cm/s; slower than this counts as standing

	/** Imported bone names carry numeric suffixes (thigh_L_41), so bones are matched by prefix. */
	int32 FindBone(const FReferenceSkeleton& Skeleton, const TCHAR* Prefix)
	{
		for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index)
		{
			if (Skeleton.GetBoneName(Index).ToString().StartsWith(Prefix))
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	/** The signed model axis closest to a direction. */
	FVector SnapToAxis(const FVector& Direction)
	{
		const FVector Abs = Direction.GetAbs();
		const FVector Axis = Abs.X >= Abs.Y && Abs.X >= Abs.Z ? FVector::XAxisVector : Abs.Y >= Abs.Z ? FVector::YAxisVector : FVector::ZAxisVector;
		return Axis * FMath::Sign(FVector::DotProduct(Direction, Axis));
	}

	/** Reference-pose transform of a bone in component space. */
	FTransform RefComponentTransform(const FReferenceSkeleton& Skeleton, int32 Index)
	{
		FTransform Result = Skeleton.GetRefBonePose()[Index];
		for (int32 Parent = Skeleton.GetParentIndex(Index); Parent != INDEX_NONE; Parent = Skeleton.GetParentIndex(Parent))
		{
			Result *= Skeleton.GetRefBonePose()[Parent];
		}
		return Result;
	}
}

AKochHookEnemy::AKochHookEnemy()
{
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(48.0f, 102.0f);
	Body = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(GetCapsuleComponent());
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	AIControllerClass = AKochHookAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	bUseControllerRotationYaw = false;
	GetCharacterMovement()->bOrientRotationToMovement = false;
	GetCharacterMovement()->bUseControllerDesiredRotation = true;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 300.0f, 0.0f);

	GhostRole = EKochGhostRole::Ambusher; // heads for where the player is going (Donk chases directly)
	DisplayName = NSLOCTEXT("KochEnemy", "PudgeName", "Pudge");

	// Big and slow, but hard to kill.
	const float Health[] = { 400.0f, 600.0f, 800.0f };
	const float Speed[] = { 300.0f, 340.0f, 380.0f };
	for (int32 i = 0; i < 3; ++i)
	{
		FKochEnemyTuning& Entry = Tuning.FindOrAdd(static_cast<EKochDifficulty>(i));
		Entry.MaxHealth = Health[i];
		Entry.RunSpeed = Speed[i];
		Entry.EngageRangeMin = 500.0f;
		Entry.EngageRangeMax = 1400.0f;
	}

	const float Windup[] = { 0.9f, 0.6f, 0.45f };
	const float HookSpeed[] = { 1300.0f, 1700.0f, 2200.0f };
	const float Cooldown[] = { 8.0f, 6.0f, 4.0f };
	for (int32 i = 0; i < 3; ++i)
	{
		FKochHookTuning& Hook = HookTuning.FindOrAdd(static_cast<EKochDifficulty>(i));
		Hook.WindupTime = Windup[i];
		Hook.HookSpeed = HookSpeed[i];
		Hook.Cooldown = Cooldown[i];
	}
}

void AKochHookEnemy::BeginPlay()
{
	Super::BeginPlay();
	// No first-person arms: keep the inherited camera off their missing head socket (it warns on every move).
	GetFirstPersonCameraComponent()->AttachToComponent(GetCapsuleComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	GetFirstPersonCameraComponent()->SetRelativeLocation(FVector(0.0, 0.0, BaseEyeHeight));
	SetUpBody();
}

void AKochHookEnemy::SetUpBody()
{
	if (!BodyMesh)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("%s has no BodyMesh."), *GetName());
		return;
	}
	Body->SetSkinnedAssetAndUpdate(BodyMesh);

	ThighL = AddPosedBone(TEXT("thigh_L"));
	ThighR = AddPosedBone(TEXT("thigh_R"));
	ArmL = AddPosedBone(TEXT("bicep_L"));
	ArmR = AddPosedBone(TEXT("bicep_R"));
	KneeL = AddPosedBone(TEXT("knee_L"), ThighL);
	KneeR = AddPosedBone(TEXT("knee_R"), ThighR);
	ElbowR = AddPosedBone(TEXT("elbow_R"), ArmR);

	// The import may leave the model lying down and at any size, so read its axes from the skeleton:
	// up is ankles to head, forward is where the toes point.
	const FReferenceSkeleton& Skeleton = BodyMesh->GetRefSkeleton();
	const int32 HookBone = FindBone(Skeleton, TEXT("weapon_rt"));
	const int32 WristBone = FindBone(Skeleton, TEXT("wrist_R"));
	HandHook = HookBone != INDEX_NONE ? Skeleton.GetBoneName(HookBone) : NAME_None;
	HookWrist = WristBone != INDEX_NONE ? Skeleton.GetBoneName(WristBone) : NAME_None;
	const int32 Ankle = FindBone(Skeleton, TEXT("ankle_L"));
	const int32 OtherAnkle = FindBone(Skeleton, TEXT("ankle_R"));
	const int32 Toe = FindBone(Skeleton, TEXT("toeBase_L"));
	const int32 HeadBone = FindBone(Skeleton, TEXT("head_"));
	FVector Up = FVector::UpVector;
	FVector Forward = FVector::ForwardVector;
	if (Ankle != INDEX_NONE && OtherAnkle != INDEX_NONE && Toe != INDEX_NONE && HeadBone != INDEX_NONE)
	{
		const FVector AnkleAt = RefComponentTransform(Skeleton, Ankle).GetTranslation();
		const FVector Feet = (AnkleAt + RefComponentTransform(Skeleton, OtherAnkle).GetTranslation()) * 0.5;
		Up = (RefComponentTransform(Skeleton, HeadBone).GetTranslation() - Feet).GetSafeNormal();
		Forward = FVector::VectorPlaneProject(RefComponentTransform(Skeleton, Toe).GetTranslation() - AnkleAt, Up).GetSafeNormal();
		// Snap to the nearest model axis: the head leans a little forward of the feet.
		Up = SnapToAxis(Up);
		Forward = SnapToAxis(FVector::VectorPlaneProject(Forward, Up));
	}
	SideAxis = FVector::CrossProduct(Up, Forward);
	const FQuat Turn = FRotationMatrix::MakeFromXZ(Forward, Up).ToQuat().Inverse();

	// Bounds after turning upright give the height and where the feet are.
	const FBoxSphereBounds Bounds = BodyMesh->GetImportedBounds();
	const FBox Upright = FBox::BuildAABB(Bounds.Origin, Bounds.BoxExtent).TransformBy(FTransform(Turn));
	const float Scale = BodyHeight / FMath::Max(Upright.GetSize().Z, UE_KINDA_SMALL_NUMBER);
	// Centre on the spine, not on the bounds: the hook sticks out far in front of the body.
	const int32 Spine = FindBone(Skeleton, TEXT("spine1_"));
	const FVector Middle = Spine != INDEX_NONE ? Turn.RotateVector(RefComponentTransform(Skeleton, Spine).GetTranslation()) : Upright.GetCenter();
	FVector Offset = -Middle * Scale;
	Offset.Z = -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight() - Upright.Min.Z * Scale;
	BodyBase = FTransform(Turn, Offset, FVector(Scale));
	Body->SetRelativeTransform(BodyBase);

	if (HeadBone != INDEX_NONE && Toe != INDEX_NONE)
	{
		const FVector HeadAt = BodyBase.TransformPosition(RefComponentTransform(Skeleton, HeadBone).GetTranslation());
		const FVector ToeAt = BodyBase.TransformPosition(RefComponentTransform(Skeleton, Toe).GetTranslation());
		UE_LOG(LogKochSimulator, Log, TEXT("%s body: scale %.1f, head at %s, left toe at %s (cm from the capsule centre)"),
			*GetName(), Scale, *HeadAt.ToCompactString(), *ToeAt.ToCompactString());
	}
}

int32 AKochHookEnemy::AddPosedBone(const TCHAR* Prefix, int32 PosedParent)
{
	const FReferenceSkeleton& Skeleton = BodyMesh->GetRefSkeleton();
	const int32 Index = FindBone(Skeleton, Prefix);
	if (Index == INDEX_NONE)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("%s: no bone starting with %s"), *GetName(), Prefix);
		return INDEX_NONE;
	}
	const int32 ParentIndex = Skeleton.GetParentIndex(Index);
	const FTransform ParentRef = ParentIndex != INDEX_NONE ? RefComponentTransform(Skeleton, ParentIndex) : FTransform::Identity;
	FPosedBone Bone;
	Bone.Name = Skeleton.GetBoneName(Index);
	Bone.Local = Skeleton.GetRefBonePose()[Index];
	Bone.ParentRotation = ParentRef.GetRotation();
	Bone.Parent = PosedParent;
	Bone.Component = Bone.Local * ParentRef;
	return Bones.Add(Bone);
}

bool AKochHookEnemy::IsHooking() const
{
	return WindupLeft > 0.0f || ActiveHook.IsValid();
}

FKochHookTuning AKochHookEnemy::CurrentHookTuning() const
{
	const FKochHookTuning* Found = HookTuning.Find(UKochDifficultySubsystem::GetCurrent(this));
	return Found ? *Found : FKochHookTuning();
}

void AKochHookEnemy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (IsAlive())
	{
		UpdateHook(DeltaSeconds);
		UpdateCleave(DeltaSeconds);
	}
	else
	{
		WindupLeft = 0.0f;
		if (AKochMeatHook* Hook = ActiveHook.Get())
		{
			Hook->Destroy();
		}
		if (bHandHookHidden)
		{
			bHandHookHidden = false;
			Body->UnHideBoneByName(HandHook); // he fell mid-throw: the hook is back in his hand
		}
	}
	UpdatePose(DeltaSeconds);
}

void AKochHookEnemy::UpdateHook(float DeltaSeconds)
{
	const UKochAwarenessComponent* Senses = GetAwareness();
	const AActor* Target = Senses ? Senses->GetTarget() : nullptr;
	const bool bCanSee = Target && Senses->HasLineOfSight() && !Target->ActorHasTag(FName("Dead"));
	const double Now = GetWorld()->GetTimeSeconds();

	if (WindupLeft > 0.0f)
	{
		WindupLeft -= DeltaSeconds;
		if (WindupLeft <= 0.0f && Target)
		{
			ThrowHook(*Target, CurrentHookTuning());
		}
		return;
	}
	if (ActiveHook.IsValid())
	{
		NextHookTime = Now + CurrentHookTuning().Cooldown; // the cooldown starts when the hook is back
		return;
	}
	if (!bCanSee || Now < NextHookTime || Senses->GetState() != EKochAwareness::Engage)
	{
		return;
	}
	const float Distance = FVector::Dist2D(GetActorLocation(), Target->GetActorLocation());
	if (Distance >= MinHookRange && Distance <= MaxHookRange)
	{
		WindupLeft = CurrentHookTuning().WindupTime;
	}
}

void AKochHookEnemy::ThrowHook(const AActor& Target, const FKochHookTuning& Hook)
{
	const FVector Hand = GetActorLocation() + AKochMeatHook::HandOffset(*this);
	const FVector Position = Target.GetActorLocation();
	const FVector Velocity = Target.GetVelocity() * FVector(1.0, 1.0, 0.0);
	const float FlightTime = FVector::Dist(Hand, Position) / Hook.HookSpeed;

	// He commits to a guess: ahead of the player, where they are, or where they will be if they turn back.
	FVector Aim = Position;
	const TCHAR* Guess = TEXT("current");
	if (Velocity.Size() > MovingSpeed)
	{
		const float Roll = FMath::FRand();
		if (Roll < ForwardGuess)
		{
			Aim += Velocity * FlightTime;
			Guess = TEXT("forward");
		}
		else if (Roll >= ForwardGuess + CurrentGuess)
		{
			Aim -= Velocity * FlightTime * BackLeadScale;
			Guess = TEXT("back");
		}
	}

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.Instigator = this;
	if (AKochMeatHook* Thrown = GetWorld()->SpawnActor<AKochMeatHook>(Hand, FRotator::ZeroRotator, Params))
	{
		Thrown->Launch(this, Aim - Hand, Hook.HookSpeed, MaxHookRange * 1.15f);
		ActiveHook = Thrown;
		ThrowBlend = 1.0f;
		UE_LOG(LogKochSimulator, Log, TEXT("%s throws the hook (guess: %s)"), *GetName(), Guess);
	}
}

void AKochHookEnemy::UpdateCleave(float DeltaSeconds)
{
	const UKochAwarenessComponent* Senses = GetAwareness();
	APawn* Target = Senses ? Cast<APawn>(Senses->GetTarget()) : nullptr;
	if (CleaveTime >= 0.0f)
	{
		const bool bWasUp = CleaveTime < CleaveWindup + CleaveDown;
		CleaveTime += DeltaSeconds;
		if (bWasUp && CleaveTime >= CleaveWindup + CleaveDown && Target && CanReach(*Target, CleaveRange + CleaveLungeReach))
		{
			LandCleave(*Target);
		}
		if (CleaveTime >= CleaveWindup + CleaveDown + CleaveRecover)
		{
			CleaveTime = -1.0f;
		}
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (Target && Now >= NextCleaveTime && !IsHooking() && !IsBlinded() && CanReach(*Target, CleaveRange))
	{
		NextCleaveTime = Now + CleaveInterval;
		CleaveTime = 0.0f;
		bCleaveLeft = !bCleaveLeft;
	}
}

bool AKochHookEnemy::CanReach(const AActor& Target, float Range) const
{
	// chest to chest, not his sight: up close his eyes look over the player's head
	FCollisionQueryParams Params(SCENE_QUERY_STAT(KochCleave), false, this);
	Params.AddIgnoredActor(&Target);
	return !Target.ActorHasTag(FName("Dead")) && !UKochPopulationSubsystem::IsPlayerShielded(this)
		&& FVector::Dist2D(GetActorLocation(), Target.GetActorLocation()) <= Range
		&& FMath::Abs(GetActorLocation().Z - Target.GetActorLocation().Z) < 150.0
		&& !GetWorld()->LineTraceTestByObjectType(GetActorLocation(), Target.GetActorLocation(), FCollisionObjectQueryParams(ECC_WorldStatic), Params);
}

void AKochHookEnemy::LandCleave(APawn& Target)
{
	const int32 Level = FMath::Clamp(static_cast<int32>(UKochDifficultySubsystem::GetCurrent(this)), 0, 2);
	const FVector Push = (Target.GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	const FHitResult Hit(&Target, nullptr, Target.GetActorLocation(), -Push);
	UGameplayStatics::ApplyPointDamage(&Target, static_cast<float>(CleaveDamage[Level]), Push, Hit, GetController(), this, UKochMeleeDamageType::StaticClass());
	if (USoundBase* Sound = LoadObject<USoundBase>(nullptr, TEXT("/Game/KochSimulator/Combat/Audio/A_impactPunch_heavy_004.A_impactPunch_heavy_004")))
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Target.GetActorLocation());
	}
}

float AKochHookEnemy::CleaveAngle() const
{
	if (CleaveTime < 0.0f)
	{
		return 0.0f;
	}
	if (CleaveTime < CleaveWindup)
	{
		return CleaveRaise * FMath::InterpEaseOut(0.0f, 1.0f, CleaveTime / CleaveWindup, 2.0f);
	}
	const float Down = CleaveTime - CleaveWindup;
	return Down < CleaveDown ? FMath::Lerp(CleaveRaise, CleaveLow, FMath::Square(Down / CleaveDown))
		: FMath::InterpEaseInOut(CleaveLow, 0.0f, FMath::Min(1.0f, (Down - CleaveDown) / CleaveRecover), 2.0f);
}

void AKochHookEnemy::UpdatePose(float DeltaSeconds)
{
	if (Bones.IsEmpty())
	{
		return;
	}
	if (!IsAlive())
	{
		// No death clip or physics body: topple over backwards.
		DeathBlend = FMath::Min(1.0f, DeathBlend + DeltaSeconds * 1.6f);
		const float Half = GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
		const FTransform Fall = FTransform(FVector(0.0, 0.0, Half)) * FTransform(FRotator(85.0 * DeathBlend, 0.0, 0.0))
			* FTransform(FVector(0.0, 0.0, -Half));
		Body->SetRelativeTransform(BodyBase * Fall);
		return;
	}

	const float Speed = GetVelocity().Size2D();
	const float Amount = FMath::Clamp(Speed / FMath::Max(GetActiveTuning().RunSpeed, 1.0f), 0.0f, 1.0f);
	WalkPhase = FMath::Fmod(WalkPhase + Speed * DeltaSeconds / StrideLength * UE_TWO_PI, UE_TWO_PI);
	const float Swing = FMath::Sin(WalkPhase) * Amount;
	const float Windup = WindupLeft > 0.0f ? 1.0f - WindupLeft / FMath::Max(CurrentHookTuning().WindupTime, 0.1f) : 0.0f;
	ThrowBlend = ActiveHook.IsValid() ? FMath::FInterpTo(ThrowBlend, 1.0f, DeltaSeconds, 10.0f) : FMath::FInterpTo(ThrowBlend, 0.0f, DeltaSeconds, 6.0f);

	// Positive angle = swing forward.
	TArray<float, TInlineAllocator<16>> Angles;
	Angles.Init(0.0f, Bones.Num());
	auto Set = [&Angles](int32 Index, float Degrees) { if (Angles.IsValidIndex(Index)) { Angles[Index] = Degrees; } };
	Set(ThighL, LegSwing * Swing);
	Set(ThighR, -LegSwing * Swing);
	Set(KneeL, -KneeBend * FMath::Max(0.0f, FMath::Cos(WalkPhase)) * Amount);
	Set(KneeR, -KneeBend * FMath::Max(0.0f, -FMath::Cos(WalkPhase)) * Amount);
	Set(ArmL, -ArmSwing * Swing);
	// Hook arm: winds up behind, then whips forward and holds the chain.
	Set(ArmR, Windup > 0.0f ? -WindupArm * Windup : FMath::Lerp(ArmSwing * Swing, 80.0f, ThrowBlend));
	Set(ElbowR, 40.0f * Windup);
	float Lean = 0.0f;
	if (CleaveTime >= 0.0f)
	{
		Set(bCleaveLeft ? ArmL : ArmR, CleaveAngle());
		const float Strike = FMath::Clamp((CleaveTime - CleaveWindup) / CleaveDown, 0.0f, 1.0f);
		const float Back = FMath::Clamp((CleaveTime - CleaveWindup - CleaveDown) / CleaveRecover, 0.0f, 1.0f);
		Lean = Strike * (1.0f - Back) - 0.35f * FMath::Min(1.0f, CleaveTime / CleaveWindup) * (1.0f - Strike); // back a little, then into it
	}
	// leans about his feet, into the chop
	const float Foot = GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	Body->SetRelativeTransform(BodyBase * FTransform(FVector(0.0, 0.0, Foot)) * FTransform(FRotator(-CleaveLean * Lean, 0.0, 0.0)) * FTransform(FVector(0.0, 0.0, -Foot)));

	// Parents first (they were added first), refreshing before children read them.
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		for (int32 Index = 0; Index < Bones.Num(); ++Index)
		{
			FPosedBone& Bone = Bones[Index];
			if ((Bone.Parent == INDEX_NONE) != (Pass == 0))
			{
				continue;
			}
			// Rotating about -SideAxis moves a hanging limb forward.
			const FQuat Turn(-SideAxis, FMath::DegreesToRadians(Angles[Index]));
			if (Bone.Parent == INDEX_NONE)
			{
				FTransform Component = Bone.Component;
				Component.SetRotation((Turn * Bone.Component.GetRotation()).GetNormalized());
				Body->SetBoneTransformByName(Bone.Name, Component, EBoneSpaces::ComponentSpace);
			}
			else
			{
				// Child of a posed bone: bend in the parent's reference frame, then follow the parent.
				const FQuat LocalRotation = Bone.ParentRotation.Inverse() * Turn * Bone.ParentRotation * Bone.Local.GetRotation();
				const FTransform ParentNow = Body->GetBoneTransformByName(Bones[Bone.Parent].Name, EBoneSpaces::ComponentSpace);
				const FTransform Local(LocalRotation.GetNormalized(), Bone.Local.GetTranslation(), Bone.Local.GetScale3D());
				Body->SetBoneTransformByName(Bone.Name, Local * ParentNow, EBoneSpaces::ComponentSpace);
			}
		}
		Body->RefreshBoneTransforms();
	}

	AKochMeatHook* Thrown = ActiveHook.Get();
	if (Thrown && !HookWrist.IsNone())
	{
		Thrown->SetChainEnd(Body->GetBoneLocation(HookWrist));
	}
	if (!HandHook.IsNone() && bHandHookHidden != (Thrown != nullptr))
	{
		bHandHookHidden = !bHandHookHidden;
		bHandHookHidden ? Body->HideBoneByName(HandHook, PBO_None) : Body->UnHideBoneByName(HandHook);
	}
}
