// Scripted autoplay of the prologue for full-run videos and repeatable perf runs: drives the real player pawn through
// the input paths (DoMove, control rotation, DoStartFiring/DoStopFiring, SelectSlot) from the street through the gate
// encounter (pepper spray, knife takedown), the alley and the yard to the Block C hall, fighting aware guards with the
// rifle on the way. Console "koch.Autoplay 1|0", cvar "koch.AutoplayGod 1" (no player damage, fixed random seed),
// command-line "-autoplay" (skips the menu and the intro card). Development builds only: inert in Shipping. Owner: R3 AI.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AudioMixerBlueprintLibrary.h"
#include "KochAutoplaySubsystem.generated.h"

class AKochEnemyCharacter;
class AKochGateEncounter;
class AShooterCharacter;

UCLASS()
class KOCHSIMULATOR_API UKochAutoplaySubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UKochAutoplaySubsystem* Get(const UObject* WorldContextObject);

	/** Starts on the prologue map (now, or when it loads if this is another map). */
	void StartAutoplay();
	void StopAutoplay(const TCHAR* Reason);
	bool IsRunning() const { return bRunning; }

	//~ UTickableWorldSubsystem: ticks only while running
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return bRunning; }
	virtual TStatId GetStatId() const override;

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	enum class EStep : uint8
	{
		Wait,          // pawn not ready / dead
		Street,        // bus stop -> curb (glance) -> zebra -> canopy
		Turnstile,     // into the lane: refused
		Questions,     // let the guard come out and ask
		Spray,         // pepper spray in the face
		Knife,         // takedown while he is blinded
		ThroughGate,   // through the opened turnstile to the inside-gate checkpoint
		DrawRifle,     // rifle out of the guitar case
		Campus,        // alley -> yard -> hall, fighting on the way
		Done
	};

	struct FKochAutoplayPoint
	{
		FVector Location;  // Z < -1e5: use the pawn's floor height
		bool bGlance = false;
	};

	UFUNCTION()
	void HandleStoryEvent(FName EventName);

	/** koch.AutoplayAudioDevice: the run plays on that output device (a real-time clock), then recording starts. */
	UFUNCTION()
	void HandleAudioDevices(const TArray<FAudioOutputDeviceInfo>& Devices);
	UFUNCTION()
	void HandleAudioDeviceSwapped(const FSwapAudioOutputResult& Result);
	void StartAudioRecording();

	/** koch.AutoplayShowcase: cut-aheads to the boss and the garden; true = this tick is handled. */
	bool UpdateShowcase(AShooterCharacter& Player, float DeltaTime, double Now, double InStep);
	void SetStep(EStep NewStep);
	void Restart(AShooterCharacter& Player);
	void SetRoute(TArray<FKochAutoplayPoint>&& Points, bool bUseNav);
	void BuildLegPath(const AShooterCharacter& Player);
	/** Walks the route; true when the last point is reached. */
	bool FollowRoute(AShooterCharacter& Player, float DeltaTime);
	void TurnTowards(AShooterCharacter& Player, const FRotator& Desired, float Speed, float DeltaTime) const;
	/** Error in degrees between the view and Point. */
	float AimAt(AShooterCharacter& Player, const FVector& Point, float Speed, float DeltaTime) const;
	void ReleaseInputs(AShooterCharacter& Player);
	bool HandsReady(const AShooterCharacter& Player, bool bWantWeapon) const;
	/** Shoots aware guards in view; true while fighting (do not walk). */
	bool UpdateCombat(AShooterCharacter& Player, float DeltaTime);
	AKochEnemyCharacter* FindTarget(const AShooterCharacter& Player) const;
	static FVector BodyPoint(const AKochEnemyCharacter& Enemy, FName Bone, float FallbackHeight);

	TWeakObjectPtr<AShooterCharacter> Pawn;
	TWeakObjectPtr<AKochGateEncounter> Encounter;
	TWeakObjectPtr<AKochEnemyCharacter> Target;

	EStep Step = EStep::Wait;
	double StepStartTime = 0.0;
	bool bRunning = false;

	/** koch.AutoplayRecordAudio: the main output is being recorded and is written out when the run stops. */
	bool bRecordingAudio = false;
	bool bStepAction = false;     // per-step one-shot (slot selected, fire started)
	double QuestioningSeenTime = -1.0;

	TArray<FKochAutoplayPoint> Route;
	int32 RouteIndex = 0;
	bool bRouteUsesNav = true;
	TArray<FVector> LegPath;       // nav path to Route[RouteIndex]
	int32 LegIndex = 0;
	FVector StuckCheckLocation = FVector::ZeroVector;
	double StuckCheckTime = 0.0;
	int32 StuckCount = 0;
	double GlanceUntil = 0.0;
	int32 GlancePhase = 0;

	// Combat
	double NextTargetScanTime = 0.0;
	double LastTargetTime = -1.0e9;
	double BurstUntil = 0.0;
	double NextBurstTime = 0.0;
	double NextErrorTime = 0.0;
	FVector AimError = FVector::ZeroVector;
	FName AimBone;
	bool bFiring = false;
	int32 BurstsSinceReload = 0;
	/** A target he could not kill in KochAutoplayMaxDuel is skipped for a while, so the run always finishes. */
	double TargetSince = 0.0;
	TWeakObjectPtr<AKochEnemyCharacter> IgnoredTarget;
	double IgnoreUntil = 0.0;
};
