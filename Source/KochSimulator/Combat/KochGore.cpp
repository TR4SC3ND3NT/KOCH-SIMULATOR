// See KochGore.h.

#include "Combat/KochGore.h"
#include "Combat/KochDamageTypes.h"
#include "Combat/KochHitReactionComponent.h"
#include "Combat/KochImpactEffects.h"
#include "Combat/KochKillFeel.h"
#include "KochSimulator.h"
#include "Components/CapsuleComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "NiagaraSystem.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
	const TCHAR* GoreFolder = TEXT("/Game/KochSimulator/Combat/Gore/");

	/** Bones outside a severed piece are collapsed onto the cut at this scale: tiny, not zero (the piece's root divides by it). */
	constexpr float GoreCollapsedScale = 0.001f;

	/** SM_Gore_Stump is 5 cm in radius. */
	constexpr float GoreStumpMeshRadius = 5.0f;

	const FName GoreNeck("neck_01");
	const FName GoreBelly("spine_01");

	template <typename T>
	T* LoadGore(const FString& Path)
	{
		const FString Package = FPackageName::ObjectPathToPackageName(Path);
		return FPackageName::DoesPackageExist(Package) ? LoadObject<T>(nullptr, *Path) : nullptr;
	}

	FString GoreAsset(const TCHAR* Name)
	{
		return FString::Printf(TEXT("%s%s.%s"), GoreFolder, Name, Name);
	}
}

// ---------------------------------------------------------------- subsystem

bool UKochGoreSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochGoreSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	// small assets, loaded once up front: the first cut must not hitch
	for (int32 Index = 1; Index <= 4; ++Index)
	{
		if (UStaticMesh* Mesh = LoadGore<UStaticMesh>(GoreAsset(*FString::Printf(TEXT("SM_Gore_Chunk_%02d"), Index))))
		{
			Chunks.Add(Mesh);
		}
	}
	for (int32 Index = 1; Index <= 2; ++Index)
	{
		if (UStaticMesh* Mesh = LoadGore<UStaticMesh>(GoreAsset(*FString::Printf(TEXT("SM_Gore_Bone_%02d"), Index))))
		{
			BoneShards.Add(Mesh);
		}
	}
	GutsCoil = LoadGore<UStaticMesh>(GoreAsset(TEXT("SM_Gore_Guts_01")));
	GutsStrand = LoadGore<UStaticMesh>(GoreAsset(TEXT("SM_Gore_Guts_02")));
	Stump = LoadGore<UStaticMesh>(GoreAsset(TEXT("SM_Gore_Stump")));
	Brain = LoadGore<UMaterialInterface>(GoreAsset(TEXT("MI_Gore_Brain")));
	BloodSpray = LoadGore<UNiagaraSystem>(GoreAsset(TEXT("NS_KochBloodSpray")));
	BloodBurst = LoadGore<UNiagaraSystem>(GoreAsset(TEXT("NS_KochBloodBurst")));
	BloodSpurt = LoadGore<UNiagaraSystem>(GoreAsset(TEXT("NS_KochBloodSpurt")));
	TearSound = LoadGore<USoundBase>(TEXT("/Game/KochSimulator/Combat/Audio/A_HeadshotCrunch.A_HeadshotCrunch"));
	SplatSound = LoadGore<USoundBase>(TEXT("/Game/KochSimulator/Combat/Audio/A_BulletImpact_Flesh_Cue.A_BulletImpact_Flesh_Cue"));

	bLoaded = Stump && Chunks.Num() > 0 && BoneShards.Num() > 0 && BloodSpray && BloodBurst && BloodSpurt;
	if (!bLoaded)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Gore: content missing under %s (run Scripts/Unreal/Combat/setup_gore.py); no dismemberment."), GoreFolder);
	}
}

void UKochGoreSubsystem::SpawnGib(UStaticMesh* Mesh, UMaterialInterface* Material, const FVector& Location, const FVector& Velocity, float Scale)
{
	UWorld* World = GetWorld();
	if (!Mesh || !World)
	{
		return;
	}
	if (!GibOwner)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		GibOwner = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
		if (!GibOwner)
		{
			return;
		}
		USceneComponent* Root = NewObject<USceneComponent>(GibOwner, TEXT("Root"));
		GibOwner->SetRootComponent(Root);
		Root->RegisterComponent();
	}

	UStaticMeshComponent* Gib = NewObject<UStaticMeshComponent>(GibOwner);
	Gib->SetStaticMesh(Mesh);
	if (Material)
	{
		Gib->SetMaterial(0, Material);
	}
	Gib->SetWorldLocationAndRotation(Location, FRotator(FMath::FRandRange(-180.0f, 180.0f), FMath::FRandRange(-180.0f, 180.0f), FMath::FRandRange(-180.0f, 180.0f)));
	Gib->SetWorldScale3D(FVector(Scale));
	Gib->SetCollisionProfileName(FName("PhysicsActor"));
	// no pawn kicks them about, no bullet stops on them
	Gib->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Gib->SetCollisionResponseToChannel(Koch::BulletChannel, ECR_Ignore);
	Gib->SetGenerateOverlapEvents(false);
	Gib->SetCastShadow(false);
	Gib->RegisterComponent();
	Gib->SetSimulatePhysics(true);
	if (FBodyInstance* Body = Gib->GetBodyInstance())
	{
		Body->SetUseCCD(true);
		Body->SetMaxDepenetrationVelocity(60.0f);
		Body->LinearDamping = 0.25f;
		Body->AngularDamping = 1.2f;
		Body->UpdateDampingProperties();
	}
	Gib->SetPhysicsLinearVelocity(Velocity);
	Gib->SetPhysicsAngularVelocityInDegrees(FMath::VRand() * FMath::FRandRange(200.0f, 900.0f));

	if (Gibs.Num() < MaxGibs)
	{
		Gibs.Add(Gib);
		return;
	}
	if (UStaticMeshComponent* Oldest = Gibs[NextGib].Get())
	{
		Oldest->DestroyComponent();
	}
	Gibs[NextGib] = Gib;
	NextGib = (NextGib + 1) % MaxGibs;
}

void UKochGoreSubsystem::AddPiece(AActor* Piece)
{
	Pieces.RemoveAll([](const TWeakObjectPtr<AActor>& Entry) { return !Entry.IsValid(); });
	Pieces.Add(Piece);
	while (Pieces.Num() > MaxPieces)
	{
		// the oldest nobody is looking at, else the oldest
		int32 Victim = 0;
		for (int32 Index = 0; Index < Pieces.Num() - 1; ++Index)
		{
			if (!Pieces[Index]->WasRecentlyRendered(0.5f))
			{
				Victim = Index;
				break;
			}
		}
		Pieces[Victim]->Destroy();
		Pieces.RemoveAt(Victim);
	}
}

int32 UKochGoreSubsystem::GetNumGibs() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<UStaticMeshComponent>& Gib : Gibs)
	{
		Count += Gib.IsValid() ? 1 : 0;
	}
	return Count;
}

int32 UKochGoreSubsystem::GetNumPieces() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AActor>& Piece : Pieces)
	{
		Count += Piece.IsValid() ? 1 : 0;
	}
	return Count;
}

// ---------------------------------------------------------------- component

UKochGoreComponent::UKochGoreComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UKochGoreComponent::BeginPlay()
{
	Super::BeginPlay();
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	Body = Character ? Character->GetMesh() : GetOwner()->FindComponentByClass<USkeletalMeshComponent>();
}

void UKochGoreComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SpurtTimer);
	}
	Super::EndPlay(EndPlayReason);
}

const UKochGoreComponent::FPartDef& UKochGoreComponent::GetDef(EKochGorePart Part)
{
	// cut bone, end bone, how far the piece reaches past the end (cm), radius (cm), mass (kg)
	static const FPartDef Defs[] =
	{
		{ nullptr,            nullptr,         0.0f,  0.0f,  0.0f },  // None
		{ TEXT("head"),       TEXT("head"),   22.0f,  7.0f,  4.5f },  // Head: the skull above the head bone; the neck is 7 cm across
		{ TEXT("upperarm_l"), TEXT("hand_l"), 16.0f,  5.5f,  4.0f },
		{ TEXT("lowerarm_l"), TEXT("hand_l"), 16.0f,  4.5f,  2.0f },
		{ TEXT("upperarm_r"), TEXT("hand_r"), 16.0f,  5.5f,  4.0f },
		{ TEXT("lowerarm_r"), TEXT("hand_r"), 16.0f,  4.5f,  2.0f },
		{ TEXT("thigh_l"),    TEXT("foot_l"),  8.0f,  8.0f, 11.0f },
		{ TEXT("calf_l"),     TEXT("foot_l"),  8.0f,  6.0f,  4.5f },
		{ TEXT("thigh_r"),    TEXT("foot_r"),  8.0f,  8.0f, 11.0f },
		{ TEXT("calf_r"),     TEXT("foot_r"),  8.0f,  6.0f,  4.5f },
		{ TEXT("spine_01"),   nullptr,         0.0f, 12.0f,  0.0f },  // Belly: opens, nothing comes off whole
	};
	static_assert(UE_ARRAY_COUNT(Defs) == static_cast<int32>(EKochGorePart::Count), "one row per part");
	return Defs[static_cast<int32>(Part)];
}

float UKochGoreComponent::GetThreshold(EKochGorePart Part) const
{
	switch (Part)
	{
	case EKochGorePart::Head: return HeadThreshold;
	case EKochGorePart::UpperArmL:
	case EKochGorePart::UpperArmR: return UpperArmThreshold;
	case EKochGorePart::LowerArmL:
	case EKochGorePart::LowerArmR: return LowerArmThreshold;
	case EKochGorePart::ThighL:
	case EKochGorePart::ThighR: return ThighThreshold;
	case EKochGorePart::CalfL:
	case EKochGorePart::CalfR: return CalfThreshold;
	case EKochGorePart::Belly: return BellyThreshold;
	default: return TNumericLimits<float>::Max();
	}
}

EKochGorePart UKochGoreComponent::FindPart(FName Bone) const
{
	// the nearest cut bone up the chain; built once (FName compares are cheap, construction is not)
	static const FName CutBones[] = { FName("head"), FName("upperarm_l"), FName("lowerarm_l"), FName("upperarm_r"), FName("lowerarm_r"),
		FName("thigh_l"), FName("calf_l"), FName("thigh_r"), FName("calf_r") };
	static const FName BellyBones[] = { FName("spine_01"), FName("spine_02"), FName("pelvis") };
	for (FName Current = Bone; !Current.IsNone(); Current = Body->GetParentBone(Current))
	{
		if (Current == GoreNeck)
		{
			return EKochGorePart::Head;
		}
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(CutBones); ++Index)
		{
			if (Current == CutBones[Index])
			{
				return static_cast<EKochGorePart>(Index + 1);
			}
		}
		for (const FName& Belly : BellyBones)
		{
			if (Current == Belly)
			{
				return EKochGorePart::Belly;
			}
		}
	}
	// the chest and shoulders bleed but do not come apart
	return EKochGorePart::None;
}

EKochGorePart UKochGoreComponent::AddHit(const FKochDamageInfo& Info)
{
	if (!Body || Info.Damage <= 0.0f || Info.BoneName.IsNone())
	{
		return EKochGorePart::None;
	}
	const EKochGorePart Part = FindPart(Info.BoneName);
	if (Part == EKochGorePart::None)
	{
		return EKochGorePart::None;
	}
	const int32 Index = static_cast<int32>(Part);
	const bool bBlade = Info.DamageType && Info.DamageType->IsChildOf(UKochMeleeDamageType::StaticClass());
	// the round's own damage (not cut down by a limb's zone multiplier, raised by a head's), closer is worse; every pellet tears
	const float Gore = FMath::Max(Info.Damage, Info.BaseDamage) * Info.GetCloseness() * (bBlade ? BladeFactor : 1.0f);

	if (bSevered[Index])
	{
		// an open belly: every hit throws more of it out
		if (Part == EKochGorePart::Belly && BellyMess < MaxBellyMess && !Info.ShotDirection.IsNearlyZero())
		{
			++BellyMess;
			const FVector Out = (FVector::UpVector * 0.6 - Info.ShotDirection.GetSafeNormal()).GetSafeNormal();
			ThrowGibs(Info.HitLocation, Out, Gore > 60.0f ? 2 : 1, 0, false, 220.0f);
			Splash(Info.HitLocation, Out);
		}
		return EKochGorePart::None;
	}
	Damage[Index] += Gore;
	return Damage[Index] >= GetThreshold(Part) ? Part : EKochGorePart::None;
}

void UKochGoreComponent::Sever(EKochGorePart Part, const FKochDamageInfo& Info)
{
	const int32 Index = static_cast<int32>(Part);
	UWorld* World = GetWorld();
	UKochGoreSubsystem* Gore = World ? World->GetSubsystem<UKochGoreSubsystem>() : nullptr;
	if (!Body || Part == EKochGorePart::None || bSevered[Index] || !Gore || !Gore->IsReady())
	{
		return;
	}
	bSevered[Index] = true;
	if (Part == EKochGorePart::Belly)
	{
		SpillGuts(Info);
		return;
	}

	const FPartDef& Def = GetDef(Part);
	const FName Cut(Def.CutBone);
	const FName Parent = Body->GetParentBone(Cut);
	if (Body->GetBoneIndex(Cut) == INDEX_NONE || Parent.IsNone())
	{
		return;
	}
	const bool bHead = Part == EKochGorePart::Head;
	const FVector CutAt = Body->GetSocketLocation(Cut);
	const FVector Outward = (CutAt - Body->GetSocketLocation(Parent)).GetSafeNormal();
	const FVector Shot = Info.ShotDirection.IsNearlyZero() ? Outward : Info.ShotDirection.GetSafeNormal();
	const float GoreScale = Info.GetGoreScale();

	// what else shows the branch: clothes following the body, a face mesh with its own animation
	TArray<USkinnedMeshComponent*, TInlineAllocator<8>> Dressing;
	TInlineComponentArray<USkinnedMeshComponent*> Skins(GetOwner());
	for (USkinnedMeshComponent* Skin : Skins)
	{
		if (Skin != Body && Skin->IsVisible() && Skin->GetSkinnedAsset() && Skin->GetBoneIndex(Cut) != INDEX_NONE)
		{
			Dressing.Add(Skin);
		}
	}

	// the piece leaves with the body part's own speed plus the blow
	FVector Velocity = Body->GetBodyInstance(Cut) ? Body->GetPhysicsLinearVelocity(Cut) : FVector::ZeroVector;
	Velocity += (Shot * 0.6 + Outward * 0.4 + FVector::UpVector * 0.3).GetSafeNormal() * (PiecePush * GoreScale);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AKochSeveredPart* Piece = World->SpawnActor<AKochSeveredPart>(AKochSeveredPart::StaticClass(), FTransform(CutAt), Params))
	{
		if (Piece->Build(*Body, Dressing, Cut, FName(Def.EndBone), Def.Extension, Def.Radius, Def.Mass, Velocity))
		{
			AddStump(Piece->GetPose(), NAME_None, CutAt, -Outward, Def.Radius);
			Gore->AddPiece(Piece);
		}
		else
		{
			// blown apart instead: the part still goes
			Piece->Destroy();
		}
	}

	HideBranch(Cut, bHead);
	if (UStaticMeshComponent* Stump = AddStump(Body, Parent, CutAt - Outward * 1.5f, Outward, Def.Radius))
	{
		Spurts.Add({ Stump, SpurtCount });
		if (!World->GetTimerManager().IsTimerActive(SpurtTimer))
		{
			World->GetTimerManager().SetTimer(SpurtTimer, this, &UKochGoreComponent::Pump, SpurtInterval, true);
		}
	}

	// the mess: spray and mist out of the wound and along the blow, meat and bone (skull and brain from a head)
	const FVector Throw = (Shot + Outward + FVector::UpVector * 0.4).GetSafeNormal();
	Splash(CutAt, Throw);
	ThrowGibs(CutAt, Throw, bHead ? 6 : 3, bHead ? 3 : 1, bHead, 380.0f * GoreScale);
	if (Gore->TearSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Gore->TearSound, CutAt);
	}
	const UKochHitReactionComponent* Reaction = GetOwner()->FindComponentByClass<UKochHitReactionComponent>();
	UKochImpactSubsystem* Impacts = World->GetSubsystem<UKochImpactSubsystem>();
	if (Impacts && Reaction && Reaction->GetReactions() && Reaction->GetReactions()->BloodEffects)
	{
		Impacts->SpawnBloodPool(*Reaction->GetReactions()->BloodEffects, CutAt, GetOwner());
	}
	// the player did that: time slows for a beat so he sees it
	if (UKochKillFeelSubsystem* KillFeel = World->GetSubsystem<UKochKillFeelSubsystem>())
	{
		KillFeel->PlayBeat(Info);
	}
}

void UKochGoreComponent::HideBranch(FName CutBone, bool bHead)
{
	Body->HideBoneByName(CutBone, EPhysBodyOp::PBO_Term);
	TInlineComponentArray<USceneComponent*> Scenes(GetOwner());
	for (USceneComponent* Scene : Scenes)
	{
		if (USkinnedMeshComponent* Skin = Cast<USkinnedMeshComponent>(Scene))
		{
			// followers draw with the body's hidden bones; a mesh with its own pose (a face) hides the branch itself
			if (Skin != Body && Skin->LeaderPoseComponent.Get() != Body && Skin->GetBoneIndex(CutBone) != INDEX_NONE)
			{
				Skin->HideBoneByName(CutBone, EPhysBodyOp::PBO_None);
			}
			continue;
		}
		// what hangs on the branch (a cap, glasses) and, with the head, the hair
		const USkinnedMeshComponent* On = Cast<USkinnedMeshComponent>(Scene->GetAttachParent());
		const FName Bone = On ? On->GetSocketBoneName(Scene->GetAttachSocketName()) : NAME_None;
		const bool bOnBranch = On && !Bone.IsNone() && (Bone == CutBone || On->BoneIsChildOf(Bone, CutBone));
		const bool bHair = bHead && Scene->GetClass()->GetName().Contains(TEXT("Groom"));
		if (bOnBranch || bHair)
		{
			Scene->SetVisibility(false, true);
		}
	}
}

UStaticMeshComponent* UKochGoreComponent::AddStump(USceneComponent* Parent, FName Socket, const FVector& Location, const FVector& Outward, float Radius) const
{
	const UKochGoreSubsystem* Gore = GetWorld()->GetSubsystem<UKochGoreSubsystem>();
	if (!Parent || !Gore || !Gore->Stump)
	{
		return nullptr;
	}
	UStaticMeshComponent* Cap = NewObject<UStaticMeshComponent>(Parent->GetOwner());
	Cap->SetStaticMesh(Gore->Stump);
	Cap->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Cap->SetWorldTransform(FTransform(FRotationMatrix::MakeFromZ(Outward).ToQuat(), Location, FVector(Radius / GoreStumpMeshRadius)));
	Cap->RegisterComponent();
	Cap->AttachToComponent(Parent, FAttachmentTransformRules::KeepWorldTransform, Socket);
	return Cap;
}

void UKochGoreComponent::SpillGuts(const FKochDamageInfo& Info)
{
	UKochGoreSubsystem* Gore = GetWorld()->GetSubsystem<UKochGoreSubsystem>();
	const FVector Shot = Info.ShotDirection.GetSafeNormal();
	// the belly opens toward the blow's side; what is inside comes out and slumps beside him
	const FVector At = Body->GetBoneIndex(GoreBelly) != INDEX_NONE ? Body->GetSocketLocation(GoreBelly) : Info.HitLocation;
	const FVector Out = (FVector::UpVector * 0.5 - Shot).GetSafeNormal();
	Gore->SpawnGib(Gore->GutsCoil, nullptr, At + Out * 10.0f, Out * 160.0f + Shot * 60.0f, 1.0f);
	Gore->SpawnGib(Gore->GutsStrand, nullptr, At + Out * 8.0f, Out * 110.0f + FMath::VRand() * 50.0f, 0.9f);
	ThrowGibs(At, Out, 4, 0, false, 300.0f);
	Splash(At, Out);
	Splash(Info.HitLocation, Shot);
	if (Gore->TearSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Gore->TearSound, At);
	}
	const UKochHitReactionComponent* Reaction = GetOwner()->FindComponentByClass<UKochHitReactionComponent>();
	UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>();
	if (Impacts && Reaction && Reaction->GetReactions() && Reaction->GetReactions()->BloodEffects)
	{
		const UKochImpactEffectSet& Effects = *Reaction->GetReactions()->BloodEffects;
		Impacts->SpawnWound(Effects, Body, GoreBelly, At, -Shot, 3.0f);
		Impacts->SpawnBloodPool(Effects, At, GetOwner());
	}
}

void UKochGoreComponent::ThrowGibs(const FVector& At, const FVector& Direction, int32 Meat, int32 Bones, bool bBrain, float Speed) const
{
	UKochGoreSubsystem* Gore = GetWorld()->GetSubsystem<UKochGoreSubsystem>();
	for (int32 Index = 0; Index < Meat; ++Index)
	{
		UMaterialInterface* Material = bBrain && Index % 2 == 0 ? Gore->Brain.Get() : nullptr;
		const FVector Velocity = FMath::VRandCone(Direction, FMath::DegreesToRadians(40.0f)) * (Speed * FMath::FRandRange(0.5f, 1.2f));
		Gore->SpawnGib(Gore->Chunks[FMath::RandHelper(Gore->Chunks.Num())], Material, At + FMath::VRand() * 3.0f, Velocity, FMath::FRandRange(0.6f, 1.3f));
	}
	for (int32 Index = 0; Index < Bones; ++Index)
	{
		const FVector Velocity = FMath::VRandCone(Direction, FMath::DegreesToRadians(50.0f)) * (Speed * FMath::FRandRange(0.6f, 1.3f));
		Gore->SpawnGib(Gore->BoneShards[FMath::RandHelper(Gore->BoneShards.Num())], nullptr, At + FMath::VRand() * 3.0f, Velocity, FMath::FRandRange(0.5f, 1.0f));
	}
}

void UKochGoreComponent::Splash(const FVector& At, const FVector& Direction) const
{
	const UKochGoreSubsystem* Gore = GetWorld()->GetSubsystem<UKochGoreSubsystem>();
	UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>();
	if (!Impacts)
	{
		return;
	}
	// forced past the effect budget: this is the moment the player is looking at
	Impacts->SpawnFX(Gore->BloodSpray, At, Direction.Rotation(), true);
	Impacts->SpawnFX(Gore->BloodSpray, At, FMath::VRandCone(Direction, FMath::DegreesToRadians(35.0f)).Rotation(), true);
	Impacts->SpawnFX(Gore->BloodBurst, At, Direction.Rotation(), true);
	if (Gore->SplatSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Gore->SplatSound, At);
	}
}

void UKochGoreComponent::Pump()
{
	const UKochGoreSubsystem* Gore = GetWorld()->GetSubsystem<UKochGoreSubsystem>();
	UKochImpactSubsystem* Impacts = GetWorld()->GetSubsystem<UKochImpactSubsystem>();
	for (int32 Index = Spurts.Num() - 1; Index >= 0; --Index)
	{
		const USceneComponent* Stump = Spurts[Index].Stump.Get();
		if (!Stump || --Spurts[Index].Left < 0 || !Gore || !Impacts)
		{
			Spurts.RemoveAtSwap(Index);
			continue;
		}
		const FVector Out = Stump->GetUpVector();
		Impacts->SpawnFX(Gore->BloodSpurt, Stump->GetComponentLocation() + Out * 2.0f, Out.Rotation(), true);
	}
	if (Spurts.IsEmpty())
	{
		GetWorld()->GetTimerManager().ClearTimer(SpurtTimer);
	}
}

// ---------------------------------------------------------------- severed piece

AKochSeveredPart::AKochSeveredPart()
{
	PrimaryActorTick.bCanEverTick = false;
	Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
	SetRootComponent(Capsule);
	Capsule->SetCollisionProfileName(FName("PhysicsActor"));
	Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(Koch::BulletChannel, ECR_Ignore);
	Capsule->SetGenerateOverlapEvents(false);
	InitialLifeSpan = 120.0f;
}

bool AKochSeveredPart::Build(USkeletalMeshComponent& Body, TConstArrayView<USkinnedMeshComponent*> Dressing, FName CutBone, FName EndBone, float Extension,
	float Radius, float Mass, const FVector& Velocity)
{
	USkinnedAsset* Asset = Body.GetSkinnedAsset();
	const TArray<FTransform>& Space = Body.GetComponentSpaceTransforms();
	const int32 Cut = Body.GetBoneIndex(CutBone);
	const int32 End = Body.GetBoneIndex(EndBone);
	if (!Asset || Cut == INDEX_NONE || End == INDEX_NONE || Space.Num() != Asset->GetRefSkeleton().GetNum())
	{
		return false;
	}
	const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
	const int32 Num = Space.Num();
	const int32 CutParent = Ref.GetParentIndex(Cut);
	if (CutParent == INDEX_NONE)
	{
		return false;
	}

	// the branch as it is now; every other bone shrunk onto the cut (their skin closes over the wound instead of showing)
	TArray<FTransform> Posed;
	Posed.SetNum(Num);
	TBitArray<> Branch(false, Num);
	const FVector CutAt = Space[Cut].GetLocation();
	for (int32 Index = 0; Index < Num; ++Index)
	{
		const int32 Parent = Ref.GetParentIndex(Index);
		// a reference skeleton lists parents before children
		Branch[Index] = Index == Cut || (Parent != INDEX_NONE && Branch[Parent]);
		Posed[Index] = Branch[Index] ? Space[Index] : FTransform(Space[Index].GetRotation(), CutAt, FVector(GoreCollapsedScale));
	}

	// the capsule: from the cut along the piece to its end
	const FTransform BodyWorld = Body.GetComponentTransform();
	const FVector Start = BodyWorld.TransformPosition(CutAt);
	const FVector EndAt = BodyWorld.TransformPosition(Space[End].GetLocation());
	const FVector Along = End != Cut ? (EndAt - Start).GetSafeNormal() : (Start - BodyWorld.TransformPosition(Space[CutParent].GetLocation())).GetSafeNormal();
	const FVector Finish = (End != Cut ? EndAt : Start) + Along * Extension;
	const float HalfLength = static_cast<float>(FVector::Dist(Start, Finish)) * 0.5f;
	SetActorLocationAndRotation((Start + Finish) * 0.5, FRotationMatrix::MakeFromZ(Along).Rotator());
	Capsule->SetCapsuleSize(Radius, FMath::Max(HalfLength + Radius * 0.5f, Radius));

	Pose = NewObject<UPoseableMeshComponent>(this, TEXT("Pose"));
	Pose->SetSkinnedAssetAndUpdate(Asset);
	for (int32 Slot = 0; Slot < Body.GetNumMaterials(); ++Slot)
	{
		Pose->SetMaterial(Slot, Body.GetMaterial(Slot));
	}
	Pose->SetOverlayMaterial(Body.GetOverlayMaterial()); // zombie skin
	Pose->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Pose->SetWorldTransform(BodyWorld);
	Pose->RegisterComponent();
	Pose->AttachToComponent(Capsule, FAttachmentTransformRules::KeepWorldTransform);
	Pose->BoneSpaceTransforms.SetNum(Num);
	for (int32 Index = 0; Index < Num; ++Index)
	{
		const int32 Parent = Ref.GetParentIndex(Index);
		Pose->BoneSpaceTransforms[Index] = Parent == INDEX_NONE ? Posed[Index] : Posed[Index].GetRelativeTransform(Posed[Parent]);
	}
	Pose->MarkRefreshTransformDirty();

	// clothes (and a face) follow the posed copy the way they followed the body
	for (USkinnedMeshComponent* Source : Dressing)
	{
		USkeletalMeshComponent* Copy = NewObject<USkeletalMeshComponent>(this);
		Copy->bDisableClothSimulation = true;
		Copy->SetSkinnedAssetAndUpdate(Source->GetSkinnedAsset());
		for (int32 Slot = 0; Slot < Source->GetNumMaterials(); ++Slot)
		{
			Copy->SetMaterial(Slot, Source->GetMaterial(Slot));
		}
		Copy->SetOverlayMaterial(Source->GetOverlayMaterial());
		Copy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Copy->SetWorldTransform(Source->GetComponentTransform());
		Copy->RegisterComponent();
		Copy->AttachToComponent(Pose, FAttachmentTransformRules::KeepWorldTransform);
		Copy->SetLeaderPoseComponent(Pose);
		Dress.Add(Copy);
	}

	Capsule->SetSimulatePhysics(true);
	Capsule->SetMassOverrideInKg(NAME_None, Mass, true);
	if (FBodyInstance* Instance = Capsule->GetBodyInstance())
	{
		Instance->SetUseCCD(true);
		Instance->SetMaxDepenetrationVelocity(60.0f);
		Instance->LinearDamping = 0.2f;
		Instance->AngularDamping = 0.8f;
		Instance->UpdateDampingProperties();
	}
	Capsule->SetPhysicsLinearVelocity(Velocity);
	Capsule->SetPhysicsAngularVelocityInDegrees(FMath::VRand() * FMath::FRandRange(180.0f, 540.0f));
	return true;
}
