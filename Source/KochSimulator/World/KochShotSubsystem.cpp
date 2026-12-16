// See KochShotSubsystem.h.

#include "KochShotSubsystem.h"
#include "KochEnemyCharacter.h"
#include "KochSimulator.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "TimerManager.h"
#include "UnrealClient.h"

bool UKochShotSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return FString(FCommandLine::Get()).Contains(TEXT("-KochShots="));
#endif
}

bool UKochShotSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game;
}

TStatId UKochShotSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UKochShotSubsystem, STATGROUP_Tickables);
}

void UKochShotSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	FString ConfigPath;
	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (!FParse::Value(FCommandLine::Get(), TEXT("KochShots="), ConfigPath) || !FFileHelper::LoadFileToString(Text, *ConfigPath)
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("KochShots: cannot read %s"), *ConfigPath);
		return;
	}
	Folder = Root->GetStringField(TEXT("folder"));

	const TArray<TSharedPtr<FJsonValue>>* ShotList;
	if (Root->TryGetArrayField(TEXT("shots"), ShotList))
	{
		for (const TSharedPtr<FJsonValue>& Value : *ShotList)
		{
			const TSharedPtr<FJsonObject> Item = Value->AsObject();
			FShot Shot;
			Shot.Name = Item->GetStringField(TEXT("name"));
			Item->TryGetStringField(TEXT("enemy"), Shot.Enemy);
			double Number = 0.0;
			if (Item->TryGetNumberField(TEXT("yaw"), Number)) { Shot.Yaw = Number; }
			if (Item->TryGetNumberField(TEXT("pitch"), Number)) { Shot.Pitch = Number; }
			if (Item->TryGetNumberField(TEXT("distance"), Number)) { Shot.Distance = Number; }
			if (Item->TryGetNumberField(TEXT("angle"), Number)) { Shot.Angle = Number; }
			if (Item->TryGetNumberField(TEXT("hold"), Number)) { Shot.Hold = Number; }
			const TArray<TSharedPtr<FJsonValue>>* Commands;
			if (Item->TryGetArrayField(TEXT("exec"), Commands))
			{
				for (const TSharedPtr<FJsonValue>& Command : *Commands)
				{
					Shot.Commands.Add(Command->AsString());
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* Pos;
			if (Item->TryGetArrayField(TEXT("pos"), Pos) && Pos->Num() == 3)
			{
				Shot.Position = FVector((*Pos)[0]->AsNumber(), (*Pos)[1]->AsNumber(), (*Pos)[2]->AsNumber());
			}
			Shots.Add(Shot);
		}
	}

	const TSharedPtr<FJsonObject>* Walk;
	if (Root->TryGetObjectField(TEXT("walk"), Walk))
	{
		WalkName = (*Walk)->GetStringField(TEXT("name"));
		double Number = 0.0;
		if ((*Walk)->TryGetNumberField(TEXT("fps"), Number)) { WalkFps = Number; }
		if ((*Walk)->TryGetNumberField(TEXT("speed"), Number)) { WalkSpeed = Number; }
		if ((*Walk)->TryGetNumberField(TEXT("eye"), Number)) { EyeHeight = Number; }
		if ((*Walk)->TryGetNumberField(TEXT("yawRate"), Number)) { YawRate = Number; }
		if ((*Walk)->TryGetNumberField(TEXT("startZ"), Number)) { WalkStartZ = Number; }
		if ((*Walk)->TryGetNumberField(TEXT("warmup"), Number)) { WarmupSeconds = Number; }
		for (const TSharedPtr<FJsonValue>& Point : (*Walk)->GetArrayField(TEXT("path")))
		{
			const TArray<TSharedPtr<FJsonValue>>& Values = Point->AsArray();
			if (Values.Num() >= 3)
			{
				FWaypoint Corner;
				Corner.Position = FVector2D(Values[0]->AsNumber(), Values[1]->AsNumber());
				Corner.Yaw = Values[2]->AsNumber();
				Corner.Pause = Values.Num() > 3 ? Values[3]->AsNumber() : 0.0;
				Path.Add(Corner);
			}
		}
	}
	UE_LOG(LogKochSimulator, Log, TEXT("KochShots: %d shots, walk with %d points, into %s"), Shots.Num(), Path.Num(), *Folder);
	InWorld.GetTimerManager().SetTimer(TickTimer, this, &UKochShotSubsystem::StepShots, 0.5f, true);
}

void UKochShotSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TickTimer);
	}
	Super::Deinitialize();
}

void UKochShotSubsystem::PlaceCamera(const FVector& Eye, const FRotator& Look) const
{
	APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	APlayerController* Controller = UGameplayStatics::GetPlayerController(this, 0);
	if (!Pawn || !Controller)
	{
		return;
	}
	// Hover in place (no gravity, no collision pushback) and stay invisible to the AI, so the picture is calm.
	Pawn->Tags.Remove(FName("Player"));
	if (ACharacter* Character = Cast<ACharacter>(Pawn))
	{
		Character->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
		Character->GetCharacterMovement()->StopMovementImmediately();
	}
	Pawn->SetActorLocationAndRotation(Eye - FVector(0.0, 0.0, Pawn->BaseEyeHeight), FRotator(0.0, Look.Yaw, 0.0), false, nullptr,
		ETeleportType::TeleportPhysics);
	Controller->SetControlRotation(Look);
}

bool UKochShotSubsystem::Place(const FShot& Shot) const
{
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn || !UGameplayStatics::GetPlayerController(this, 0))
	{
		return false;
	}
	FVector Eye = Shot.Position;
	FRotator Look(Shot.Pitch, Shot.Yaw, 0.0);
	if (!Shot.Enemy.IsEmpty())
	{
		const AKochEnemyCharacter* Target = nullptr;
		for (TActorIterator<AKochEnemyCharacter> It(GetWorld()); It; ++It)
		{
			if (It->IsAlive() && It->GetName().Contains(Shot.Enemy))
			{
				Target = *It;
				break;
			}
		}
		if (!Target)
		{
			return false; // not spawned yet
		}
		// Stand around him, turning until nothing (trees, walls) is in the way.
		const FVector Aim = Target->GetActorLocation() + FVector(0.0, 0.0, 30.0);
		FCollisionQueryParams Params(NAME_None, false, Target);
		Params.AddIgnoredActor(Pawn);
		float BestScore = -1000.0f;
		for (const float Turn : { 0.0f, 25.0f, -25.0f, 50.0f, -50.0f, 75.0f, -75.0f, 100.0f, -100.0f, 140.0f, -140.0f, 180.0f })
		{
			for (const float Scale : { 1.0f, 0.75f, 0.55f })
			{
				const FVector Stand = Target->GetActorLocation()
					+ FRotator(0.0, Shot.Angle + Turn, 0.0).RotateVector(Target->GetActorForwardVector()) * Shot.Distance * Scale;
				const FVector Candidate(Stand.X, Stand.Y, Target->GetActorLocation().Z + 40.0);
				const FVector Eyes = Candidate + FVector(0.0, 0.0, Pawn->BaseEyeHeight);
				float Clear = 0.0f; // clear when the line reaches him and the lines to the points above and below do too
				for (const FVector Offset : { FVector::ZeroVector, FVector(0.0, 0.0, 70.0), FVector(0.0, 0.0, -20.0) })
				{
					Clear += GetWorld()->LineTraceTestByChannel(Eyes, Aim + Offset, ECC_Visibility, Params) ? 0.0f : 1.0f;
				}
				const float Score = Clear * 10.0f - FMath::Abs(Turn) * 0.01f + Scale;
				if (Score > BestScore)
				{
					BestScore = Score;
					Eye = Candidate;
					Look = (Aim - Eyes).Rotation();
				}
			}
		}
	}
	PlaceCamera(Eye, Look);
	return true;
}

void UKochShotSubsystem::StepShots()
{
	UWorld* World = GetWorld();
	if (bWalking)
	{
		return;
	}
	if (Index >= Shots.Num())
	{
		if (Path.Num() >= 2)
		{
			bWalking = true;
			WalkPosition = Path[0].Position;
			WalkYaw = Path[0].Yaw;
			WalkEyeZ = WalkStartZ;
			PauseFrames = FMath::Max(1, FMath::RoundToInt(FMath::Max(Path[0].Pause, 6.0f) * WalkFps));
			UE_LOG(LogKochSimulator, Log, TEXT("KochShots: walk %s starts"), *WalkName);
			return;
		}
		UE_LOG(LogKochSimulator, Log, TEXT("KochShots: done"));
		FPlatformMisc::RequestExit(false);
		return;
	}
	const FShot& Shot = Shots[Index];
	const double Now = World->GetTimeSeconds();
	if (PlacedAt < 0.0)
	{
		if (Place(Shot))
		{
			PlacedAt = Now;
			bRequested = false;
			for (const FString& Command : Shot.Commands)
			{
				GEngine->Exec(World, *Command); // e.g. console variables to compare looks between pictures
			}
		}
		return;
	}
	if (!bRequested && Now - PlacedAt >= Shot.Hold)
	{
		Place(Shot); // the player may have been moved by physics or an enemy meanwhile
		// -KochShotsNoUI: scene only (loading-screen stills), else with the HUD (hand-in shots)
		static const bool bNoUI = FParse::Param(FCommandLine::Get(), TEXT("KochShotsNoUI"));
		FScreenshotRequest::RequestScreenshot(Folder / (Shot.Name + TEXT(".png")), /*bShowUI*/ !bNoUI, /*bAddFilenameSuffix*/ false);
		bRequested = true;
		UE_LOG(LogKochSimulator, Log, TEXT("KochShots: requested %s"), *Shot.Name);
		return;
	}
	if (bRequested && Now - PlacedAt >= Shot.Hold + 2.0)
	{
		++Index;
		PlacedAt = -1.0;
	}
}

void UKochShotSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (bWalking)
	{
		StepWalk();
	}
}

void UKochShotSubsystem::StepWalk()
{
	// One saved picture per step; wait until the previous one is written.
	if (FScreenshotRequest::IsScreenshotRequested())
	{
		return;
	}
	UWorld* World = GetWorld();
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn)
	{
		return;
	}
	const float Dt = 1.0f / WalkFps;

	// Let the world stream in and shaders compile at the first waypoint before any picture counts (wall-clock time).
	if (WalkBegin < 0.0)
	{
		WalkBegin = FPlatformTime::Seconds();
	}
	if (FPlatformTime::Seconds() - WalkBegin < WarmupSeconds)
	{
		PlaceCamera(FVector(WalkPosition, WalkEyeZ > -1.0e8f ? WalkEyeZ : 800.0f), FRotator(0.0, WalkYaw, 0.0));
		return;
	}

	if (PauseFrames > 0)
	{
		--PauseFrames; // standing at a waypoint
	}
	else
	{
		const FWaypoint& Target = Path[Waypoint + 1];
		const FVector2D ToTarget = Target.Position - WalkPosition;
		const float Step = WalkSpeed * Dt;
		if (ToTarget.Size() <= Step)
		{
			WalkPosition = Target.Position;
			++Waypoint;
			PauseFrames = FMath::RoundToInt(Target.Pause * WalkFps);
			if (Waypoint + 1 >= Path.Num())
			{
				UE_LOG(LogKochSimulator, Log, TEXT("KochShots: walk %s done after %d frames"), *WalkName, WalkFrame);
				FPlatformMisc::RequestExit(false);
				return;
			}
		}
		else
		{
			WalkPosition += ToTarget.GetSafeNormal() * Step;
			StepPhase += Dt * 2.0f * UE_TWO_PI; // 2 steps a second
		}
	}

	// Turn toward the yaw of the segment's far waypoint, at a human pace.
	const float WantedYaw = Path[FMath::Min(Waypoint + 1, Path.Num() - 1)].Yaw;
	WalkYaw += FMath::Clamp(FMath::FindDeltaAngleDegrees(WalkYaw, WantedYaw), -YawRate * Dt, YawRate * Dt);

	// Ground height under the walker; smoothed so stairs and kerbs do not jerk the picture.
	FHitResult Floor;
	FCollisionQueryParams Params(NAME_None, false, Pawn);
	const float TraceFrom = WalkEyeZ > -1.0e8f ? WalkEyeZ + 40.0f : 1500.0f;
	if (World->LineTraceSingleByChannel(Floor, FVector(WalkPosition, TraceFrom), FVector(WalkPosition, TraceFrom - 900.0f), ECC_Visibility, Params))
	{
		const float Wanted = Floor.ImpactPoint.Z + EyeHeight;
		WalkEyeZ = WalkEyeZ > -1.0e8f ? FMath::FInterpConstantTo(WalkEyeZ, Wanted, Dt, 300.0f) : Wanted;
	}
	const float Bob = PauseFrames > 0 ? 0.0f : 1.2f * FMath::Sin(StepPhase);
	PlaceCamera(FVector(WalkPosition, WalkEyeZ + Bob), FRotator(0.0, WalkYaw, 0.0));

	FScreenshotRequest::RequestScreenshot(Folder / FString::Printf(TEXT("%s_%05d.png"), *WalkName, WalkFrame++), /*bShowUI*/ true, false);
}
