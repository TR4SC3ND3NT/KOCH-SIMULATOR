// A staged fight on the route (Block C hall, Pudge on the second floor, Donk in the garden): starts when the player walks in
// or on a story event, sends waves from hidden spots (classrooms, corridor ends), optionally around a boss with a health
// bar, then fires WonEvent, which opens the next checkpoint. Starts over when the player dies; stays won in a save.
// Placed by Scripts/Unreal/ai/setup_encounters.py. The security chief keeps his own AKochBossArena. Owner: R3 AI.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KochEncounter.generated.h"

class AKochEnemyCharacter;
class UBoxComponent;

UCLASS()
class KOCHSIMULATOR_API AKochEncounter : public AActor
{
	GENERATED_BODY()

public:
	AKochEncounter();

	bool IsRunning() const { return bRunning; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void HandleStoryEvent(FName EventName);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Encounter")
	TObjectPtr<UBoxComponent> Trigger;

	/** Starts on this event instead of the trigger box; None = the box. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter")
	FName StartEvent;

	/** The box does nothing until this event fired; None = open. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter")
	FName RequiredEvent;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter")
	FName WonEvent;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter")
	FText StartObjective;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter")
	FText WonObjective;

	/** Enemies per wave; the next wave comes when the last one is down. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter")
	TArray<int32> Waves;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter")
	TArray<TSubclassOf<AKochEnemyCharacter>> WaveClasses;

	/** World spots (cm, a little above the floor); ones the player cannot see are preferred. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter")
	TArray<FVector> SpawnPoints;

	/** At most this many of its enemies at once (frame budget). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter", meta = (ClampMin = 1))
	int32 MaxAlive = 6;

	/** Placed guards this close to the player leave when it starts (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter", meta = (Units = "cm"))
	float ClearRadius = 3000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter|Boss")
	TSubclassOf<AKochEnemyCharacter> BossClass;

	/** He appears at the one farthest from the player. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter|Boss")
	TArray<FVector> BossPoints;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter|Boss")
	FText BossName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter|Boss")
	FText BossLine;

	/** Story event with a cutscene that introduces him (he stands there dormant meanwhile); None = straight into the fight. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter|Boss")
	FName BossIntroEvent;

	/** Multiplies his tuned health on every difficulty. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter|Boss", meta = (ClampMin = 1))
	float BossHealthScale = 6.0f;

	/** While he lives: this many helpers every HelperInterval seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter|Boss", meta = (ClampMin = 0))
	int32 Helpers = 2;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Encounter|Boss", meta = (ClampMin = 1, Units = "s"))
	float HelperInterval = 14.0f;

private:
	APawn* GetPlayer() const;
	void TryStart();
	void Update();
	/** The moment he falls: the world slows down and his name goes across the screen. */
	void CelebrateBoss();
	void Win();
	void Stop();
	void HandlePlayerRespawned(APawn* NewPawn);
	AKochEnemyCharacter* SpawnAt(TSubclassOf<AKochEnemyCharacter> Class, const FVector& Spot, APawn& Player) const;
	bool PickSpawnPoint(const APawn& Player, FVector& OutSpot) const;

	TArray<TWeakObjectPtr<AKochEnemyCharacter>> Alive;
	TWeakObjectPtr<AKochEnemyCharacter> Boss;
	FTimerHandle UpdateTimer;
	FTimerHandle RestartTimer;
	double WinAt = 0.0;
	FDelegateHandle RespawnHandle;
	int32 WaveIndex = 0;
	int32 ToSpawn = 0;
	double NextHelpers = 0.0;
	double WaveStart = 0.0;
	bool bRunning = false;
	bool bWon = false;
	bool bBossSpawned = false;
	bool bBossFell = false;
};
