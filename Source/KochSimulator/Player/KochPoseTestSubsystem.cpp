// See KochPoseTestSubsystem.h.

#include "Player/KochPoseTestSubsystem.h"
#include "Player/KochStanceComponent.h"
#include "Player/KochTrueFirstPersonComponent.h"
#include "Player/KochItemArmsAnimInstance.h"
#include "Weapons/KochInventoryComponent.h"
#include "Variant_Shooter/ShooterCharacter.h"
#include "ShooterWeapon.h"
#include "KochSimulator.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

namespace
{
	enum class EPoseStage : uint8
	{
		Unarmed, Draw, Hip, Aim, Walk, Sprint, Crouch, Stand, LookUp, LookDown, Level, Fire, Reload, Turn, GunThrow, Holster,
		Knife, Stab, Spray, Spraying, Throw, Pistol, Shotgun, Smg, Count
	};

	struct FPoseStage
	{
		const TCHAR* Name;
		float Duration;     // s
		float Shots[3];     // s into the stage; negative = unused
	};

	// shots late in a stage show the settled pose; Stand, Fire and Turn are caught mid-motion on purpose
	const FPoseStage PoseStages[] =
	{
		{ TEXT("unarmed"),  1.0f, { 0.8f, -1.0f, -1.0f } },
		{ TEXT("draw"),     1.6f, { 0.3f, 0.7f, 1.1f } },
		{ TEXT("hip"),      1.0f, { 0.8f, -1.0f, -1.0f } },
		{ TEXT("aim"),      1.2f, { 1.0f, -1.0f, -1.0f } },
		{ TEXT("walk"),     1.4f, { 1.1f, -1.0f, -1.0f } },
		{ TEXT("sprint"),   1.6f, { 1.3f, -1.0f, -1.0f } },
		{ TEXT("crouch"),   1.2f, { 0.25f, 1.0f, -1.0f } },
		{ TEXT("stand"),    1.2f, { 0.25f, 1.0f, -1.0f } },
		{ TEXT("lookup"),   1.0f, { 0.8f, -1.0f, -1.0f } },
		{ TEXT("lookdown"), 1.0f, { 0.8f, -1.0f, -1.0f } },
		{ TEXT("level"),    0.5f, { -1.0f, -1.0f, -1.0f } },
		{ TEXT("fire"),     0.8f, { 0.1f, -1.0f, -1.0f } },
		{ TEXT("reload"),   3.2f, { 0.5f, 1.2f, 2.0f } },
		{ TEXT("turn"),     0.8f, { 0.4f, -1.0f, -1.0f } },
		{ TEXT("gunthrow"), 1.2f, { 0.26f, -1.0f, -1.0f } },
		{ TEXT("holster"),  1.5f, { 0.15f, 0.5f, 0.85f } },
		{ TEXT("knife"),    1.2f, { 0.12f, 1.0f, -1.0f } },
		{ TEXT("stab"),     0.9f, { 0.08f, 0.2f, 0.45f } },
		{ TEXT("spray"),    1.2f, { 0.12f, 1.0f, -1.0f } },
		{ TEXT("spraying"), 0.8f, { 0.4f, -1.0f, -1.0f } },
		{ TEXT("throw"),    1.2f, { 0.5f, -1.0f, -1.0f } },
		{ TEXT("pistol"),   1.6f, { 1.3f, -1.0f, -1.0f } },
		{ TEXT("shotgun"),  1.6f, { 1.3f, -1.0f, -1.0f } },
		{ TEXT("smg"),      1.6f, { 1.3f, -1.0f, -1.0f } },
	};
	static_assert(UE_ARRAY_COUNT(PoseStages) == static_cast<int32>(EPoseStage::Count), "one row per stage");

	constexpr float PoseTestLookPitch = 50.0f;    // degrees for the look up / down stages

	const TCHAR* PoseTestPistolClass = TEXT("/Game/KochSimulator/Weapons/BP_Pistol_Koch_Player.BP_Pistol_Koch_Player_C");
	const TCHAR* PoseTestShotgunClass = TEXT("/Game/KochSimulator/Weapons/BP_Shotgun_Koch_Player.BP_Shotgun_Koch_Player_C");
	const TCHAR* PoseTestSmgClass = TEXT("/Game/KochSimulator/Weapons/BP_SMG_Koch_Player.BP_SMG_Koch_Player_C");

	/** Puts a fresh gun in its slot and draws it. */
	void PoseTestDrawGun(UKochInventoryComponent& Inventory, const TCHAR* ClassPath)
	{
		if (UClass* GunClass = LoadClass<AShooterWeapon>(nullptr, ClassPath))
		{
			Inventory.AddWeapon(GunClass, true);
		}
		else
		{
			UE_LOG(LogKochSimulator, Warning, TEXT("PoseTest: %s not found"), ClassPath);
		}
	}

	const TCHAR* PoseTestKnifeClass = TEXT("/Game/KochSimulator/Combat/Items/BP_KochKnife.BP_KochKnife_C");
	const TCHAR* PoseTestSprayClass = TEXT("/Game/KochSimulator/Combat/Items/BP_KochPepperSpray.BP_KochPepperSpray_C");

	/** Puts a fresh hand item in its slot and draws it. */
	void PoseTestDrawItem(UKochInventoryComponent& Inventory, const TCHAR* ClassPath)
	{
		if (UClass* ItemClass = LoadClass<AActor>(nullptr, ClassPath))
		{
			Inventory.AddItem(ItemClass, true);
		}
		else
		{
			UE_LOG(LogKochSimulator, Warning, TEXT("PoseTest: %s not found"), ClassPath);
		}
	}
	constexpr float PoseTestTurnRate = 360.0f;    // degrees per second for the fast turn
	constexpr float PoseTestLookRate = 150.0f;    // degrees per second for looking up and down
	constexpr float PoseTestAutoStartDelay = 4.0f; // s after the map starts (streaming, hero spawn)
	constexpr float PoseTestHitch = 0.05f;        // s: longer frames (screenshots) skip the pop check

	FAutoConsoleCommandWithWorld GPoseTestCommand(
		TEXT("koch.PoseTest"),
		TEXT("Player animation self-test: screenshots to Saved/PoseTest/ and per-stage numbers in the log."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UKochPoseTestSubsystem* Test = World ? World->GetSubsystem<UKochPoseTestSubsystem>() : nullptr)
			{
				Test->Start();
			}
		}));
}

bool UKochPoseTestSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return Super::ShouldCreateSubsystem(Outer);
#endif
}

bool UKochPoseTestSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochPoseTestSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (FParse::Param(FCommandLine::Get(), TEXT("posetest")))
	{
		bQuitWhenDone = FParse::Param(FCommandLine::Get(), TEXT("posetestquit"));
		InWorld.GetTimerManager().SetTimer(AutoStartTimer, this, &UKochPoseTestSubsystem::Start, PoseTestAutoStartDelay, false);
	}
}

TStatId UKochPoseTestSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UKochPoseTestSubsystem, STATGROUP_Tickables);
}

void UKochPoseTestSubsystem::Start()
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	AShooterCharacter* Character = Player ? Cast<AShooterCharacter>(Player->GetPawn()) : nullptr;
	if (!Character || !Character->GetInventory())
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("PoseTest: no player hero"));
		return;
	}
	Hero = Character;
	// the guards answer the fire stage; the poses, not the fight, are under test (the -game run exits after)
	if (IConsoleVariable* God = IConsoleManager::Get().FindConsoleVariable(TEXT("koch.God")))
	{
		God->Set(1, ECVF_SetByCode);
	}
	Folder = FPaths::ProjectSavedDir() / TEXT("PoseTest");
	Summary.Reset();
	Summary.Add(TEXT("stage,aim_deg,sight_deg,hand_r_cm,hand_l_cm,gun_pop_cm,cam_pop_cm,finger_cuts,frames"));
	StageIndex = 0;
	bRunning = true;
	EnterStage();
	UE_LOG(LogKochSimulator, Display, TEXT("PoseTest: started, output %s"), *Folder);
}

void UKochPoseTestSubsystem::EnterStage()
{
	StageTime = 0.0f;
	NextShot = 0;
	Stats = FStageStats();
	bHasLast = false;

	AShooterCharacter* Character = Hero.Get();
	APlayerController* Player = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
	if (!Character || !Player)
	{
		return;
	}
	UKochInventoryComponent* Inventory = Character->GetInventory();
	UKochStanceComponent* Stance = Character->FindComponentByClass<UKochStanceComponent>();
	AShooterWeapon* Weapon = Inventory->GetHeldWeapon();
	FRotator View = Player->GetControlRotation();

	switch (static_cast<EPoseStage>(StageIndex))
	{
	case EPoseStage::Unarmed:
		if (Inventory->HasAnythingInHand())
		{
			Inventory->ToggleHolster();
		}
		View.Pitch = 0.0;
		Player->SetControlRotation(View);
		break;
	case EPoseStage::Draw:     Inventory->SelectSlot(EKochItemSlot::Primary); break;
	case EPoseStage::Aim:      if (Stance) { Stance->StartAim(); } break;
	case EPoseStage::Sprint:   if (Stance) { Stance->StartSprint(); } break;
	case EPoseStage::Crouch:   if (Stance) { Stance->PressCrouch(); } break;
	case EPoseStage::Stand:    if (Stance) { Stance->ReleaseCrouch(); } break;
	case EPoseStage::LookUp:   TargetPitch = PoseTestLookPitch; break;
	case EPoseStage::LookDown: TargetPitch = -PoseTestLookPitch; break;
	case EPoseStage::Level:    TargetPitch = 0.0f; break;
	case EPoseStage::Fire:     if (Weapon) { Weapon->StartFiring(); } break;
	case EPoseStage::Reload:   Inventory->Reload(); break;
	case EPoseStage::Holster:  Inventory->ToggleHolster(); break;
	case EPoseStage::Knife:    PoseTestDrawItem(*Inventory, PoseTestKnifeClass); break;
	case EPoseStage::Spray:    PoseTestDrawItem(*Inventory, PoseTestSprayClass); break;
	case EPoseStage::Stab:
	case EPoseStage::Spraying: Inventory->StartUse(); break;
	case EPoseStage::GunThrow:
	case EPoseStage::Throw:    Inventory->Throw(false); break;
	case EPoseStage::Pistol:   PoseTestDrawGun(*Inventory, PoseTestPistolClass); break;
	case EPoseStage::Shotgun:  PoseTestDrawGun(*Inventory, PoseTestShotgunClass); break;
	case EPoseStage::Smg:      PoseTestDrawGun(*Inventory, PoseTestSmgClass); break;
	default: break;
	}
}

void UKochPoseTestSubsystem::LeaveStage()
{
	const FPoseStage& Row = PoseStages[StageIndex];
	const FString Line = FString::Printf(TEXT("%s,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d"), Row.Name,
		Stats.AimDegrees, Stats.SightDegrees, Stats.HandRight, Stats.HandLeft, Stats.GunPop, Stats.CameraPop, Stats.FingerCuts, Stats.Frames);
	Summary.Add(Line);
	UE_LOG(LogKochSimulator, Display, TEXT("PoseTest %-8s aim %5.2f deg | sight %5.2f deg | hand R %5.2f cm, L %5.2f cm | pop gun %5.2f cm, cam %5.2f cm | finger cuts %d"),
		Row.Name, Stats.AimDegrees, Stats.SightDegrees, Stats.HandRight, Stats.HandLeft, Stats.GunPop, Stats.CameraPop, Stats.FingerCuts);

	AShooterCharacter* Character = Hero.Get();
	if (!Character)
	{
		return;
	}
	UKochStanceComponent* Stance = Character->FindComponentByClass<UKochStanceComponent>();
	AShooterWeapon* Weapon = Character->GetInventory() ? Character->GetInventory()->GetHeldWeapon() : nullptr;
	switch (static_cast<EPoseStage>(StageIndex))
	{
	case EPoseStage::Aim:    if (Stance) { Stance->StopAim(); } break;
	case EPoseStage::Sprint: if (Stance) { Stance->StopSprint(); } break;
	case EPoseStage::Fire:   if (Weapon) { Weapon->StopFiring(); } break;
	case EPoseStage::Stab:
	case EPoseStage::Spraying: if (Character->GetInventory()) { Character->GetInventory()->StopUse(); } break;
	default: break;
	}
}

void UKochPoseTestSubsystem::Tick(float DeltaTime)
{
	AShooterCharacter* Character = Hero.Get();
	if (!Character || Character->IsDead())
	{
		Finish(TEXT("hero gone"));
		return;
	}
	StageTime += DeltaTime;
	const EPoseStage Stage = static_cast<EPoseStage>(StageIndex);

	// measure this frame as it is rendered, before the drive below changes the view for the next one
	if (DeltaTime > PoseTestHitch)
	{
		bHasLast = false; // a hitch is not a pop
	}
	Measure(*Character);

	// continuous drive: walking and sprinting forward, the fast turn
	if (Stage == EPoseStage::Walk || Stage == EPoseStage::Sprint)
	{
		Character->AddMovementInput(Character->GetActorForwardVector(), 1.0f);
	}
	if (Stage == EPoseStage::LookUp || Stage == EPoseStage::LookDown || Stage == EPoseStage::Level)
	{
		if (APlayerController* Player = Cast<APlayerController>(Character->GetController()))
		{
			FRotator View = Player->GetControlRotation();
			View.Pitch = FMath::FixedTurn(FRotator::NormalizeAxis(View.Pitch), TargetPitch, PoseTestLookRate * DeltaTime);
			Player->SetControlRotation(View);
		}
	}
	if (Stage == EPoseStage::Turn)
	{
		if (APlayerController* Player = Cast<APlayerController>(Character->GetController()))
		{
			FRotator View = Player->GetControlRotation();
			View.Yaw += PoseTestTurnRate * DeltaTime;
			Player->SetControlRotation(View);
		}
	}
	if (Stage == EPoseStage::Fire && StageTime > 0.35f)
	{
		if (AShooterWeapon* Weapon = Character->GetInventory()->GetHeldWeapon())
		{
			Weapon->StopFiring();
		}
	}

	const FPoseStage& Row = PoseStages[StageIndex];
	if (NextShot < UE_ARRAY_COUNT(Row.Shots) && Row.Shots[NextShot] >= 0.0f && StageTime >= Row.Shots[NextShot]
		&& !FScreenshotRequest::IsScreenshotRequested())
	{
		const FString File = Folder / FString::Printf(TEXT("%02d_%s_%d.png"), StageIndex, Row.Name, NextShot);
		FScreenshotRequest::RequestScreenshot(File, /*bShowUI*/ false, /*bAddFilenameSuffix*/ false);
		++NextShot;
		LogShotState(*Character, FPaths::GetBaseFilename(File));
	}

	if (StageTime >= Row.Duration)
	{
		LeaveStage();
		if (++StageIndex >= static_cast<int32>(EPoseStage::Count))
		{
			Finish(TEXT("done"));
			return;
		}
		EnterStage();
	}
}

void UKochPoseTestSubsystem::Measure(AShooterCharacter& Character)
{
	// everything from the components, in one consistent frame: the camera component still carries last frame's rotation
	// here, so the rendered view is rebuilt from its location and this frame's control rotation
	const APlayerController* Player = Cast<APlayerController>(Character.GetController());
	const UCameraComponent* Camera = Character.GetFirstPersonCameraComponent();
	if (!Player || !Camera)
	{
		return;
	}
	++Stats.Frames;
	const FTransform View(Player->GetControlRotation(), Camera->GetComponentLocation());
	// settled half of the stage, and not a hitch frame (the camera component lags the view by a whole long frame there)
	const bool bSettled = StageTime >= PoseStages[StageIndex].Duration * 0.5f && GetWorld()->GetDeltaSeconds() <= PoseTestHitch;

	// camera from the capsule's base, world axes: a pop is a step much larger than the previous frame's step
	FVector Base = Character.GetActorLocation();
	Base.Z -= Character.GetSimpleCollisionHalfHeight();
	const FVector CameraInActor = View.GetLocation() - Base;
	if (bHasLast)
	{
		const FVector Step = CameraInActor - LastCameraInActor;
		const float Pop = static_cast<float>((Step - LastCameraStep).Size());
		if (Pop > Stats.CameraPop && Pop > 5.0f)
		{
			UE_LOG(LogKochSimulator, Display, TEXT("PoseTest   cam pop %.1f cm at %.2f s: step %s, crouched %d"), Pop, StageTime, *Step.ToCompactString(), Character.bIsCrouched ? 1 : 0);
		}
		Stats.CameraPop = FMath::Max(Stats.CameraPop, Pop);
		LastCameraStep = Step;
	}
	LastCameraInActor = CameraInActor;

	const AShooterWeapon* Weapon = Character.GetInventory()->GetHeldWeapon();
	const USkeletalMeshComponent* Gun = Weapon ? Weapon->GetGameplayMesh() : nullptr;
	const UKochTrueFirstPersonComponent* TrueFp = Character.FindComponentByClass<UKochTrueFirstPersonComponent>();
	const USceneComponent* Pivot = TrueFp ? TrueFp->GetWeaponPivot() : nullptr;
	// knife / spray: "hand R" is the item arms' hand off the item's grip
	const USkeletalMeshComponent* ItemArms = TrueFp ? TrueFp->GetItemArms() : nullptr;
	if (ItemArms && ItemArms->IsVisible())
	{
		if (const UKochItemArmsAnimInstance* ItemAnim = Cast<UKochItemArmsAnimInstance>(ItemArms->GetAnimInstance()))
		{
			Stats.HandRight = FMath::Max(Stats.HandRight, ItemAnim->GetHandError());
			Stats.HandLeft = FMath::Max(Stats.HandLeft, ItemAnim->GetLeftHandError());
		}
	}
	if (Gun && Pivot && Gun->GetAttachParent() == Pivot)
	{
		// the gun as it will be rendered this frame
		const FTransform GunView = Gun->GetRelativeTransform() * Pivot->GetRelativeTransform();
		const FTransform GunWorld = GunView * View;
		const FTransform ToGun = GunWorld.GetRelativeTransform(Gun->GetComponentTransform());
		if (bSettled)
		{
			const FVector Bore = ToGun.TransformVectorNoScale(Weapon->GetMuzzleTransform().GetRotation().GetForwardVector());
			Stats.AimDegrees = FMath::Max(Stats.AimDegrees, static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(View.GetRotation().GetForwardVector() | Bore, -1.0, 1.0)))));
			const UKochStanceComponent* Stance = Character.FindComponentByClass<UKochStanceComponent>();
			if (Stance && Stance->GetAimAlpha() > 0.99f)
			{
				const FVector Sight = View.InverseTransformPosition(ToGun.TransformPosition(Weapon->GetSightLocation()));
				Stats.SightDegrees = FMath::Max(Stats.SightDegrees, static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(FVector2D(Sight.Y, Sight.Z).Size(), Sight.X))));
			}
			FKochGunHold Hold;
			const USkeletalMeshComponent* Body = Character.GetMesh();
			if (Body && TrueFp->GetArmIKTargets(Hold))
			{
				const FVector& LeftGrip = Hold.LeftGrip;
				// right: knuckle on the pistol grip when the gun has one, else the wrist where the clip's hold puts it
				const float RightError = Hold.bRightGrip
					? static_cast<float>(FVector::Dist(GunWorld.TransformPosition(Hold.RightGrip), Body->GetSocketLocation(TEXT("middle_01_r"))))
					: static_cast<float>(FVector::Dist((Hold.GunRelHand.Inverse() * GunWorld).GetLocation(), Body->GetSocketLocation(TEXT("hand_r"))));
				Stats.HandRight = FMath::Max(Stats.HandRight, RightError);
				Stats.FingerCuts = FMath::Max(Stats.FingerCuts, CountFingerCuts(Character, nullptr, &GunWorld));
				Stats.HandLeft = FMath::Max(Stats.HandLeft, static_cast<float>(FVector::Dist(GunWorld.TransformPosition(LeftGrip), Body->GetSocketLocation(TEXT("middle_01_l")))));
			}
		}
		if (bHasLast)
		{
			Stats.GunPop = FMath::Max(Stats.GunPop, static_cast<float>((GunView.GetLocation() - LastGunInView).Size()));
		}
		LastGunInView = GunView.GetLocation();
	}
	bHasLast = true;
}

int32 UKochPoseTestSubsystem::CountFingerCuts(const AShooterCharacter& Character, FString* OutNames, const FTransform* RenderedGun)
{
	const AShooterWeapon* Weapon = Character.GetInventory()->GetHeldWeapon();
	const USkeletalMeshComponent* Gun = Weapon ? Weapon->GetGameplayMesh() : nullptr;
	const USkeletalMeshComponent* Body = Character.GetMesh();
	if (!Gun || !Body)
	{
		return 0;
	}
	// the visible model(s) on the gun mesh, tested against their own triangles (LOD0 render data, read on the CPU):
	// the models have no collision, and this works the same for every gun
	struct FModelTriangles
	{
		FTransform ToLocal;
		const FStaticMeshLODResources* Lod = nullptr;
	};
	TArray<FModelTriangles, TInlineAllocator<4>> Models;
	for (USceneComponent* Child : Gun->GetAttachChildren())
	{
		const UStaticMeshComponent* Model = Cast<UStaticMeshComponent>(Child);
		const UStaticMesh* Mesh = Model && Model->IsVisible() ? Model->GetStaticMesh() : nullptr;
		const FStaticMeshRenderData* Render = Mesh ? Mesh->GetRenderData() : nullptr;
		if (Render && Render->LODResources.Num() > 0 && Render->LODResources[0].IndexBuffer.GetNumIndices() > 0)
		{
			// where the model will be drawn: the gun component may still carry last frame's camera rotation here
			const FTransform ModelWorld = RenderedGun
				? Model->GetComponentTransform().GetRelativeTransform(Gun->GetComponentTransform()) * *RenderedGun
				: Model->GetComponentTransform();
			Models.Add({ ModelWorld, &Render->LODResources[0] });
		}
	}
	auto Crosses = [&](const FVector& A, const FVector& B)
	{
		for (const FModelTriangles& Model : Models)
		{
			const FVector LocalA = Model.ToLocal.InverseTransformPosition(A);
			const FVector LocalB = Model.ToLocal.InverseTransformPosition(B);
			const FBox Segment = FBox(LocalA.ComponentMin(LocalB), LocalA.ComponentMax(LocalB));
			const FPositionVertexBuffer& Positions = Model.Lod->VertexBuffers.PositionVertexBuffer;
			const FIndexArrayView Indices = Model.Lod->IndexBuffer.GetArrayView();
			for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
			{
				const FVector P0(Positions.VertexPosition(Indices[I]));
				const FVector P1(Positions.VertexPosition(Indices[I + 1]));
				const FVector P2(Positions.VertexPosition(Indices[I + 2]));
				const FBox Tri = FBox(P0.ComponentMin(P1).ComponentMin(P2), P0.ComponentMax(P1).ComponentMax(P2));
				FVector Point;
				FVector Normal;
				if (Tri.Intersect(Segment) && FMath::SegmentTriangleIntersection(LocalA, LocalB, P0, P1, P2, Point, Normal))
				{
					return true;
				}
			}
		}
		return false;
	};
	if (OutNames && Models.IsEmpty())
	{
		OutNames->Append(TEXT(" [no readable gun triangles]"));
	}
	if (OutNames && !Models.IsEmpty())
	{
		// detector check: a line straight through the model's middle must cross it
		const FModelTriangles& First = Models[0];
		const FVector Centre = First.ToLocal.TransformPosition(FVector(First.Lod->VertexBuffers.PositionVertexBuffer.VertexPosition(0)));
		OutNames->Appendf(TEXT(" [check: %s]"), Crosses(Centre + FVector(0, 0, 30), Centre - FVector(0, 0, 30)) ? TEXT("detector ok") : TEXT("DETECTOR MISSES"));
	}
	static const TCHAR* Digits[] = { TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };
	int32 Cuts = 0;
	for (const TCHAR* Side : { TEXT("l"), TEXT("r") })
	{
		const FVector Wrist = Body->GetSocketLocation(FName(*FString::Printf(TEXT("hand_%s"), Side)));
		for (const TCHAR* Digit : Digits)
		{
			FVector Joint[4];
			bool bOk = true;
			for (int32 I = 0; I < 3; ++I)
			{
				const FName Bone(*FString::Printf(TEXT("%s_0%d_%s"), Digit, I + 1, Side));
				bOk &= Body->GetBoneIndex(Bone) != INDEX_NONE;
				Joint[I] = bOk ? Body->GetSocketLocation(Bone) : FVector::ZeroVector;
			}
			if (!bOk)
			{
				continue;
			}
			Joint[3] = Joint[2] + (Joint[2] - Joint[1]) * 0.85;
			const FVector Points[5] = { Wrist, Joint[0], Joint[1], Joint[2], Joint[3] };
			for (int32 I = 0; I < 4; ++I)
			{
				if (Crosses(Points[I], Points[I + 1]))
				{
					++Cuts;
					if (OutNames)
					{
						static const TCHAR* Segments[] = { TEXT("palm"), TEXT("base"), TEXT("mid"), TEXT("tip") };
						OutNames->Appendf(TEXT(" %s.%s.%s"), Side, Digit, Segments[I]);
					}
				}
			}
		}
	}
	return Cuts;
}

void UKochPoseTestSubsystem::LogShotState(AShooterCharacter& Character, const FString& Shot) const
{
	FString CutNames;
	const int32 Cuts = CountFingerCuts(Character, &CutNames);
	UE_LOG(LogKochSimulator, Display, TEXT("PoseTest   shot %s: finger cuts %d:%s"), *Shot, Cuts, *CutNames);
	const AShooterWeapon* Weapon = Character.GetInventory()->GetHeldWeapon();
	const USkeletalMeshComponent* Gun = Weapon ? Weapon->GetGameplayMesh() : nullptr;
	const UKochTrueFirstPersonComponent* TrueFp = Character.FindComponentByClass<UKochTrueFirstPersonComponent>();
	const USceneComponent* Pivot = TrueFp ? TrueFp->GetWeaponPivot() : nullptr;
	const USceneComponent* Parent = Gun ? Gun->GetAttachParent() : nullptr;
	UE_LOG(LogKochSimulator, Display, TEXT("PoseTest   shot %s: gun on %s/%s, pivot %s %s, gun rel %s %s, crouched %d, pitch %.0f"), *Shot,
		Parent ? *Parent->GetName() : TEXT("-"), Gun ? *Gun->GetAttachSocketName().ToString() : TEXT("-"),
		Pivot ? *Pivot->GetRelativeLocation().ToCompactString() : TEXT("-"), Pivot ? *Pivot->GetRelativeRotation().ToCompactString() : TEXT("-"),
		Gun ? *Gun->GetRelativeLocation().ToCompactString() : TEXT("-"), Gun ? *Gun->GetRelativeRotation().ToCompactString() : TEXT("-"),
		Character.bIsCrouched ? 1 : 0, Character.GetControlRotation().Pitch);

	// knife / spray / throw arms in camera space (cm): shoulders and hands, the item errors
	const USkeletalMeshComponent* ItemArms = TrueFp ? TrueFp->GetItemArms() : nullptr;
	const USceneComponent* ArmsCamera = ItemArms ? ItemArms->GetAttachParent() : nullptr;
	if (ItemArms && ArmsCamera && ItemArms->IsVisible())
	{
		const FTransform& ToCamera = ArmsCamera->GetComponentTransform();
		auto InCamera = [&](const TCHAR* Bone) { return ToCamera.InverseTransformPosition(ItemArms->GetSocketLocation(Bone)).ToCompactString(); };
		const UKochItemArmsAnimInstance* ItemAnim = Cast<UKochItemArmsAnimInstance>(ItemArms->GetAnimInstance());
		UE_LOG(LogKochSimulator, Display, TEXT("PoseTest   shot %s: item arms shoulder L %s R %s, hand L %s R %s, errors L %.1f R %.1f cm, case %.2f"), *Shot,
			*InCamera(TEXT("upperarm_l")), *InCamera(TEXT("upperarm_r")), *InCamera(TEXT("hand_l")), *InCamera(TEXT("hand_r")),
			ItemAnim ? ItemAnim->GetLeftHandError() : -1.0f, ItemAnim ? ItemAnim->GetHandError() : -1.0f, TrueFp->GetCaseProgress());
		// each hand in the rifle's frame: the item arms' (case sequence) against the pack's own (they match on the hold)
		if (const USkeletalMeshComponent* Rifle = TrueFp->GetAuthoredGun())
		{
			const FTransform& RifleWorld = Rifle->GetComponentTransform();
			auto InRifle = [&RifleWorld](const USkeletalMeshComponent* Arms, const TCHAR* Bone)
			{
				return Arms ? RifleWorld.InverseTransformPosition(Arms->GetSocketLocation(Bone)).ToCompactString() : FString(TEXT("-"));
			};
			UE_LOG(LogKochSimulator, Display, TEXT("PoseTest   shot %s: rifle at %s; in rifle frame: item hand R %s L %s, pack hand R %s L %s"), *Shot,
				*ToCamera.InverseTransformPosition(RifleWorld.GetLocation()).ToCompactString(),
				*InRifle(ItemArms, TEXT("hand_r")), *InRifle(ItemArms, TEXT("hand_l")),
				*InRifle(TrueFp->GetAuthoredArms(), TEXT("hand_r")), *InRifle(TrueFp->GetAuthoredArms(), TEXT("hand_l")));
		}
		if (const UStaticMeshComponent* Grenade = TrueFp->GetThrowGrenade())
		{
			UE_LOG(LogKochSimulator, Display, TEXT("PoseTest   shot %s: grenade %s at %s scale %s, %.1f cm from hand L, throw time %.3f s"), *Shot,
				Grenade->IsVisible() ? TEXT("shown") : TEXT("hidden"), *ToCamera.InverseTransformPosition(Grenade->GetComponentLocation()).ToCompactString(),
				*Grenade->GetComponentScale().ToCompactString(), FVector::Dist(Grenade->GetComponentLocation(), ItemArms->GetSocketLocation(TEXT("hand_l"))),
				Character.GetInventory()->GetThrowTime());
		}
	}

	// support hand in view space (X ahead, Y right, Z up): fingers (wrist -> middle knuckle) and palm normal
	const USkeletalMeshComponent* Body = Character.GetMesh();
	const UCameraComponent* Camera = Character.GetFirstPersonCameraComponent();
	if (Body && Camera && Gun)
	{
		const FQuat View = Character.GetControlRotation().Quaternion();
		const FVector Wrist = Body->GetSocketLocation(TEXT("hand_l"));
		const FVector Fingers = View.UnrotateVector(Body->GetSocketLocation(TEXT("middle_01_l")) - Wrist).GetSafeNormal();
		const FVector Across = View.UnrotateVector(Body->GetSocketLocation(TEXT("index_01_l")) - Body->GetSocketLocation(TEXT("pinky_01_l")));
		const FVector Palm = FVector::CrossProduct(Across, Fingers).GetSafeNormal();
		const FVector GunAt = View.UnrotateVector(Gun->GetComponentLocation() - Camera->GetComponentLocation());
		UE_LOG(LogKochSimulator, Display, TEXT("PoseTest   hand L: fingers %s palm %s wrist %s gun %s (view space)"), *Fingers.ToCompactString(),
			*Palm.ToCompactString(), *View.UnrotateVector(Wrist - Camera->GetComponentLocation()).ToCompactString(), *GunAt.ToCompactString());
		const FTransform& GunT = Gun->GetComponentTransform();
		UE_LOG(LogKochSimulator, Display, TEXT("PoseTest   thumbs (view space): left tip %s, right tip %s"),
			*View.UnrotateVector(Body->GetSocketLocation(TEXT("thumb_03_l")) - Camera->GetComponentLocation()).ToCompactString(),
			*View.UnrotateVector(Body->GetSocketLocation(TEXT("thumb_03_r")) - Camera->GetComponentLocation()).ToCompactString());
		TInlineComponentArray<UStaticMeshComponent*> Meshes(&Character);
		for (const UStaticMeshComponent* Mesh : Meshes)
		{
			if (Mesh->GetName() == TEXT("HeroWatch"))
			{
				const FVector Elbow = Body->GetSocketLocation(TEXT("lowerarm_l"));
				const FVector Axis = (Wrist - Elbow).GetSafeNormal();
				const FVector At = Mesh->GetComponentLocation();
				UE_LOG(LogKochSimulator, Display, TEXT("PoseTest   watch: %.1f cm up the forearm, %.1f cm off its axis, strap axis to forearm %.0f deg, visible %d"),
					static_cast<float>((Wrist - At) | Axis), static_cast<float>(FVector::CrossProduct(At - Wrist, Axis).Size()),
					FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FMath::Abs(Mesh->GetForwardVector() | Axis), 0.0, 1.0))), Mesh->IsVisible() ? 1 : 0);
			}
		}
		UE_LOG(LogKochSimulator, Display, TEXT("PoseTest   hand R in gun space: wrist %s knuckle %s, index tip side %s"),
			*GunT.InverseTransformPosition(Body->GetSocketLocation(TEXT("hand_r"))).ToCompactString(),
			*GunT.InverseTransformPosition(Body->GetSocketLocation(TEXT("middle_01_r"))).ToCompactString(),
			*GunT.InverseTransformPosition(Body->GetSocketLocation(TEXT("index_03_r"))).ToCompactString());
	}
}

void UKochPoseTestSubsystem::Finish(const TCHAR* Reason)
{
	bRunning = false;
	const FString File = Folder / TEXT("summary.csv");
	FFileHelper::SaveStringToFile(FString::Join(Summary, TEXT("\n")), *File);
	UE_LOG(LogKochSimulator, Display, TEXT("PoseTest: %s, summary %s"), Reason, *File);
	if (bQuitWhenDone)
	{
		// one more frame so the last screenshot is written
		GetWorld()->GetTimerManager().SetTimerForNextTick([]() { FPlatformMisc::RequestExit(false, TEXT("PoseTest")); });
	}
}
