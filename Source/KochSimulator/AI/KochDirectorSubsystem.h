// Pacing director, after Left 4 Dead's AI Director (Booth, AIIDE 2009): the player's intensity rises with damage taken,
// kills and contact, and decays once the fight is over; the pacing runs BuildUp -> Peak (hold) -> Relax (a breather)
// -> BuildUp. It also owns the hunter (AKochHunter) with Alien: Isolation's two-brain rule: it knows where the player is
// but only hints the hunter toward his area, raises a menace gauge while the hunter is close, and sends him away at its
// peak or during Relax. Music and PA read the pacing. 0.5 s timer, no Tick. koch.Hunter 0 = no hunter. Owner: R3 AI.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AI/KochAlertSubsystem.h"
#include "KochDirectorSubsystem.generated.h"

class AKochHunter;
class APawn;
struct FKochKillInfo;

UENUM(BlueprintType)
enum class EKochPacing : uint8
{
	BuildUp, // threats may come
	Peak,    // intensity maxed: hold briefly, then back off
	Relax    // breathing room: no new pressure, the hunter stays away
};

DECLARE_MULTICAST_DELEGATE_OneParam(FKochPacingChanged, EKochPacing /*NewPacing*/);

UCLASS()
class KOCHSIMULATOR_API UKochDirectorSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Null outside game/PIE worlds. */
	static UKochDirectorSubsystem* Get(const UObject* WorldContextObject);

	/** 0..1: how hard the last seconds were for the player. */
	float GetIntensity() const { return Intensity; }

	EKochPacing GetPacing() const { return Pacing; }

	/** 0..1: how long the hunter has been on top of the player; at 1 he is sent away. */
	float GetMenace() const { return Menace; }

	/** A reachable point near (not at) the player's area for the hunter to head to; false = no hint yet. */
	bool GetHunterHint(FVector& OutLocation) const;

	/** The hunter must leave now (menace peaked, Relax, a cutscene or a respawn). */
	bool ShouldHunterRetreat() const;

	/** Called by the hunter when he reaches a retreat spot out of sight: he waits there until this returns false. */
	FVector GetRetreatLocation() const { return RetreatLocation; }

	/** The hunter fell (his toughness ran out): the player earned a long breather. */
	void ReportHunterDowned();

	AKochHunter* GetHunter() const { return Hunter.Get(); }

	/** Living enemies the director sent (hordes and specials). */
	int32 GetSpawnedAlive() const;

	/** A hold-out finale is running (until "Finale.Won"). */
	bool IsFinaleRunning() const { return FinaleUntil > 0.0; }

	FKochPacingChanged OnPacingChanged;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	void Update();
	void UpdatePacing(double Now);
	void UpdateHunter(const APawn& Player, double Now);
	void SetPacing(EKochPacing NewPacing, double Now);
	void TryBindPlayer();
	void AddIntensity(float Amount);
	void BeginRetreat(double Now, float MinSeconds, float MaxSeconds);
	bool PickRetreatLocation(const APawn& Player);
	bool SpawnHunter(const APawn& Player);
	/** Reachable point Min..Max cm from Origin that Player cannot see; false if none was found. */
	bool FindHiddenPoint(const APawn& Player, const FVector& Origin, float MinDistance, float MaxDistance, FVector& OutPoint) const;

	UFUNCTION()
	void HandlePlayerDamaged(float LifePercent);

	UFUNCTION()
	void HandleKill(const FKochKillInfo& Kill);

	UFUNCTION()
	void HandleStoryEvent(FName EventName);

	UFUNCTION()
	void HandleAlertChanged(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel);

	void HandlePlayerRespawned(APawn* NewPawn);
	void HandleRestored();
	FDelegateHandle RestoredHandle;

	// Left 4 Dead population: hordes (waves of security squads hunting the player), specials, the finale hold-out.
	void UpdatePopulation(const APawn& Player, double Now);
	void UpdateFinale(double Now);
	/** Sends Count horde members now (a "panic event"); returns how many spawned. */
	int32 SpawnHorde(const APawn& Player, int32 Count);
	bool SpawnSpecial(const APawn& Player);
	/** One enemy of Class out of the player's sight, sent straight at him. */
	class AKochEnemyCharacter* SpawnHunting(UClass* Class, const APawn& Player, float MinDistance, float MaxDistance);
	/** Far, unseen, long-lived director spawns are removed (they never reached the player). */
	void CleanupStragglers(const APawn& Player, double Now);
	int32 CountAlive(bool bSpecials) const;
	/** Director spawns plus the population's placed guards: one budget for all combat AI. */
	int32 CombatAIAlive() const;
	bool CanSpawnNow() const;
	int32 HordeSize() const;

	struct FDirectorSpawn
	{
		TWeakObjectPtr<class AKochEnemyCharacter> Enemy;
		double SpawnTime = 0.0;
		bool bSpecial = false;
	};
	TArray<FDirectorSpawn> Spawned;

	TWeakObjectPtr<APawn> BoundPawn;
	TWeakObjectPtr<AKochHunter> Hunter;
	FTimerHandle UpdateTimer;
	FDelegateHandle RespawnHandle;
	FVector HunterHint = FVector::ZeroVector;
	FVector RetreatLocation = FVector::ZeroVector;
	float Intensity = 0.0f;
	float Menace = 0.0f;
	float LastLifePercent = 1.0f;
	double PacingSince = 0.0;
	double LastHurtTime = -1.0e9;
	double NextHintTime = 0.0;
	double RetreatUntil = 0.0;
	double HunterDueTime = -1.0;   // when the hunter first appears (set by "Gate.Won"); < 0 = not yet
	double NextHordeTime = 0.0;
	double NextSpecialTime = 0.0;
	double FinaleUntil = -1.0;     // > 0 while the hold-out runs
	double NextFinaleWave = 0.0;
	double NextFinaleSpecial = 0.0;
	int32 FinaleShownSeconds = -1;
	bool bCampaign = false;        // past the gate: the director may send threats
	bool bBossFight = false;
	bool bFirstAlarmPanic = false;
	EKochPacing Pacing = EKochPacing::BuildUp;
	bool bAlarm = false;
	bool bHasHint = false;
	bool bRetreating = false;
	bool bHunterSpawned = false;
};
