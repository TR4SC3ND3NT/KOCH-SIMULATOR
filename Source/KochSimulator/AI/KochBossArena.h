// Boss arena: when the player walks in (and koch.Boss is on) the boss is spawned on the ground at BossSpawn, site guards
// nearby are cleared, the HUD bar shows (the boss drives it) and "Boss.Start" fires; "Boss.Defeated" when he dies.
// A player death before that removes the boss and his dogs and re-arms the arena. Placed by Scripts/Unreal/ai/setup_boss.py.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KochBossArena.generated.h"

class AKochBoss;
class APawn;
class UBoxComponent;
class UPrimitiveComponent;

UCLASS()
class KOCHSIMULATOR_API AKochBossArena : public AActor
{
	GENERATED_BODY()

public:
	AKochBossArena();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	/** Walking in here starts the fight (tall: the editor height is a hint). */
	UPROPERTY(VisibleAnywhere, Category = "Koch|Boss")
	TObjectPtr<UBoxComponent> Trigger;

	/** Where he appears (projected to the ground at run time). */
	UPROPERTY(VisibleAnywhere, Category = "Koch|Boss")
	TObjectPtr<USceneComponent> BossSpawn;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss")
	TSubclassOf<AKochBoss> BossClass;

	/** Site guards this close to the arena leave when the fight starts (cm). */
	UPROPERTY(EditAnywhere, Category = "Koch|Boss", meta = (Units = "cm"))
	float ClearRadius = 3500.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss")
	FText IntroSpeaker;

	UPROPERTY(EditAnywhere, Category = "Koch|Boss")
	FText IntroLine;

private:
	void StartBoss(APawn& Player);

	/** After the intro cutscene (or at once without one): the boss engages the player. */
	void BeginFight();
	void CheckBoss();
	void HandlePlayerRespawned(APawn* NewPawn);
	void RemoveBoss();

	TWeakObjectPtr<AKochBoss> Boss;
	bool bDefeated = false;
	FTimerHandle CheckTimer;
	FDelegateHandle RespawnHandle;
};
