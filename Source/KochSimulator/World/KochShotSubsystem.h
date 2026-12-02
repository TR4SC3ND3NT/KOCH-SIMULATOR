// Development tool for hand-in screenshots and video frames: with -KochShots=<json file> the game moves the player to
// each listed camera, waits for streaming and shaders, saves a PNG and quits after the last one. An optional "walk"
// saves one PNG per step along a path, for a video. Not built in Shipping.
// Format: { "folder": "C:/out",
//   "shots": [ { "name": "gate", "pos": [x,y,z], "yaw": 0, "pitch": 0, "hold": 8 },
//              { "name": "pudge", "enemy": "Pudge", "distance": 450, "angle": 0, "hold": 6 } ],
//   "walk": { "name": "hall", "fps": 15, "speed": 140, "eye": 165, "yawRate": 90, "path": [[x, y, yaw, pauseSeconds], ...] } }
// "pos" is the eye position in world cm; "enemy" stands the player that far from the first enemy whose name matches.
// Run it with -benchmark -fps=15 so every frame lasts 1/15 s, and with koch.God 1.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochShotSubsystem.generated.h"

UCLASS()
class KOCHSIMULATOR_API UKochShotSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FShot
	{
		FString Name;
		FString Enemy;
		FVector Position = FVector::ZeroVector;
		float Yaw = 0.0f;
		float Pitch = 0.0f;
		float Distance = 450.0f;
		/** Preferred side to look from, degrees around the enemy (0 = in front of him, 90 = his right). */
		float Angle = 0.0f;
		float Hold = 6.0f;
		/** Console commands run when the camera is placed. */
		TArray<FString> Commands;
	};

	struct FWaypoint
	{
		FVector2D Position = FVector2D::ZeroVector;
		float Yaw = 0.0f;
		float Pause = 0.0f;
	};

	void StepShots();
	void StepWalk();
	bool Place(const FShot& Shot) const;
	void PlaceCamera(const FVector& Eye, const FRotator& Look) const;

	TArray<FShot> Shots;
	TArray<FWaypoint> Path;
	FString Folder;
	FString WalkName;
	FTimerHandle TickTimer;
	int32 Index = 0;
	double PlacedAt = -1.0;
	bool bRequested = false;

	bool bWalking = false;
	int32 WalkFrame = 0;
	int32 Waypoint = 0;
	int32 PauseFrames = 0;
	float WalkFps = 15.0f;
	float WalkSpeed = 140.0f;
	float EyeHeight = 165.0f;
	float YawRate = 90.0f;
	FVector2D WalkPosition = FVector2D::ZeroVector;
	float WalkYaw = 0.0f;
	float WarmupSeconds = 45.0f; // wall-clock seconds at the first waypoint before the first picture
	double WalkBegin = -1.0;
	float WalkStartZ = -1.0e9f; // eye height at the first waypoint; unset = traced from above
	float WalkEyeZ = 0.0f;
	float StepPhase = 0.0f;
};
