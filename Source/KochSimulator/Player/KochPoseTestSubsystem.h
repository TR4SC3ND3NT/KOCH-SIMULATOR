// Animation self-test for the player (console: koch.PoseTest): drives the hero through idle, draw, hip, aim, walk,
// sprint, crouch, stand, look up/down, fire, reload, a fast turn and holster; saves one screenshot per moment to
// Saved/PoseTest/ and logs per-stage numbers (gun aim error, aimed sight offset on screen, hand-to-grip distances,
// frame-to-frame pops of gun and camera) so every animation change is checked the same way. Not in Shipping. Owner: R3.
// Standalone: -posetest starts it once the hero is in the world, -posetestquit closes the game afterwards (for loops):
//   UnrealEditor.exe KochSimulator.uproject L_GreyboxTest -game -windowed -ResX=1600 -ResY=900 -posetest -posetestquit

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochPoseTestSubsystem.generated.h"

class AShooterCharacter;

UCLASS()
class KOCHSIMULATOR_API UKochPoseTestSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Runs the stages on the first local player's pawn (needs a gun in the Primary slot). */
	void Start();
	bool IsRunning() const { return bRunning; }

	//~ UTickableWorldSubsystem: ticks only while running
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return bRunning; }
	virtual TStatId GetStatId() const override;

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:
	/** Worst values seen in the current stage (aim, sight and hands: settled second half only). */
	struct FStageStats
	{
		float AimDegrees = 0.0f;   // muzzle direction vs view direction
		float SightDegrees = 0.0f; // aimed sight off the view axis
		float HandRight = 0.0f;    // hand_r from where the gun's grip needs it (cm)
		float HandLeft = 0.0f;     // left knuckles from the gun's left-hand grip (cm)
		float GunPop = 0.0f;       // gun jump relative to the view in one frame (cm)
		float CameraPop = 0.0f;    // camera jump relative to the capsule beyond its smooth motion (cm)
		int32 FingerCuts = 0;      // finger segments crossing the gun model's surface (most in one frame)
		int32 Frames = 0;
	};

	void EnterStage();
	void LeaveStage();
	void Measure(AShooterCharacter& Hero);
	/** One log line per screenshot: where the gun hangs, the pivot pose, stance (for reading the sheet). */
	void LogShotState(AShooterCharacter& Hero, const FString& Shot) const;

	/** Finger segments (palm to tip, both hands) that cross the visible gun model's triangles; names in OutNames if given. */
	static int32 CountFingerCuts(const AShooterCharacter& Hero, FString* OutNames, const FTransform* RenderedGun = nullptr);
	void Finish(const TCHAR* Reason);

	TWeakObjectPtr<AShooterCharacter> Hero;
	bool bRunning = false;
	int32 StageIndex = 0;
	float StageTime = 0.0f;
	int32 NextShot = 0;
	FStageStats Stats;
	FString Folder;
	TArray<FString> Summary;

	/** Previous frame's gun (view space) and camera (capsule space) positions, and the camera's last step. */
	FVector LastGunInView = FVector::ZeroVector;
	FVector LastCameraInActor = FVector::ZeroVector;
	FVector LastCameraStep = FVector::ZeroVector;
	bool bHasLast = false;
	bool bQuitWhenDone = false;
	/** Pitch the look stages turn the view to (degrees), at PoseTestLookRate. */
	float TargetPitch = 0.0f;
	FTimerHandle AutoStartTimer;
};
