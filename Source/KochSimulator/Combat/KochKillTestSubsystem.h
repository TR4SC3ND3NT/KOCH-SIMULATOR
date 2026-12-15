// Kill self-test (console: koch.KillTest): spawns a guard 2.5-5 m ahead of the hero and kills him with real rounds (the weapon
// data's bullet through UKochBallisticsSubsystem) in the head, chest, stomach and with a shotgun, then shoots the corpse.
// Logs per case how fast and far his bodies and his dropped gun move, whether he sinks into the floor, the blood counts, and
// saves screenshots to Saved/KillTest/. Not in Shipping. Owner: R3.
// Standalone: -killtest starts it once the hero is in the world, -killtestquit closes the game afterwards
// (Scripts/Unreal/Combat/kill_loop.sh); -killtestclass=/Game/.../BP_X.BP_X_C picks the enemy (default: the level's first spawner's).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochKillTestSubsystem.generated.h"

class AShooterCharacter;
class AShooterNPC;
class UKochWeaponData;
class USkeletalMeshComponent;

UCLASS()
class KOCHSIMULATOR_API UKochKillTestSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	void Start();

	//~ UTickableWorldSubsystem: ticks only while running
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return bRunning; }
	virtual TStatId GetStatId() const override;

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:
	enum class EPhase : uint8 { Settle, Shooting, Watch, CorpseWatch };

	/** Worst values of one case. Speeds cm/s, distances cm, times s after death. */
	struct FCaseStats
	{
		int32 Shots = 0;
		bool bKilled = false;
		bool bDyingSlowly = false;
		float MaxBodySpeed = 0.0f;
		FName MaxBodyBone;
		float MaxBodyTime = 0.0f;
		float LateBodySpeed = 0.0f;   // after KillTestLateTime: twitching / jitter
		float PelvisTravel = 0.0f;    // horizontal, from where he died
		float PelvisRise = 0.0f;      // above where it was at death (a body thrown up)
		float LowestBody = 0.0f;      // lowest body centre above the floor (negative: in the floor)
		float PushAlongShot = 0.0f;   // pelvis velocity along the shot at the first watched frames (cm/s)
		float GunMaxSpeed = 0.0f;
		float GunTravel = 0.0f;
		float GunEndHeight = 0.0f;
		float EndSpeed = 0.0f;        // fastest body at the end of the watch
		float CorpseMaxSpeed = 0.0f;
		FName CorpseMaxBone;
		float CorpseTravel = 0.0f;
	};

	void StartCase();
	void SpawnEnemy();
	/** One round (or a shotgun's pellets) from the hero's eyes at Bone of the target. */
	void Shoot(FName Bone, const UKochWeaponData& Data);
	void OnDied();
	void Measure();
	void EndCase();
	void Finish(const TCHAR* Reason);
	void Screenshot(const TCHAR* Label, bool bShowUI = false);
	void LogRagdoll(const USkeletalMeshComponent& Body) const;
	/** Floor height under a point (trace down, ignoring the target and the hero). */
	float FindFloor(const FVector& At) const;

	TWeakObjectPtr<AShooterCharacter> Hero;
	TWeakObjectPtr<AShooterNPC> Target;

	UPROPERTY(Transient)
	TObjectPtr<UClass> EnemyClass;

	UPROPERTY(Transient)
	TObjectPtr<UKochWeaponData> CaseWeapon;

	UPROPERTY(Transient)
	TObjectPtr<UKochWeaponData> CorpseWeapon;

	bool bRunning = false;
	bool bQuitWhenDone = false;
	int32 CaseIndex = 0;
	EPhase Phase = EPhase::Settle;
	float PhaseTime = 0.0f;
	float NextShotTime = 0.0f;
	int32 NextScreenshot = 0;
	int32 CorpseShots = 0;
	/** s left for the hero to draw the AK before the first case. */
	float DrawTimeLeft = 0.0f;

	/** -killtestrealfire: the hero's own AK fires (released the next frame); -killtestnoshots: no screenshots (a recording). */
	bool bRealFire = false;
	bool bNoShots = false;
	bool bReleaseTrigger = false;
	FCaseStats Stats;

	/** At the moment of death (world space). */
	FVector DeathPelvis = FVector::ZeroVector;
	FVector DeathGun = FVector::ZeroVector;
	FVector ShotDirection = FVector::ZeroVector;
	/** Before the corpse shot. */
	FVector CorpsePelvis = FVector::ZeroVector;
	float Floor = 0.0f;

	FString Folder;
	TArray<FString> Summary;
	FTimerHandle AutoStartTimer;
	/** r.MotionBlurQuality before the test (screenshots after a snap turn are smeared otherwise). */
	int32 SavedMotionBlur = -1;
};
