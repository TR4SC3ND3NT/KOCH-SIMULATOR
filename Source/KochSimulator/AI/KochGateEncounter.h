// Gate checkpoint encounter (prologue): the turnstile refuses the player (red light, buzz), the guard walks out and
// questions him. Win = the guard is dead or blinded (pepper spray): the passage opens, "Gate.Won", new objective; a gun
// kill also raises the site Alarm. Fail = hesitating, walking off or a botched attack: the guard draws, raises the
// alarm and shoots ("Gate.Failed"). Resets when the player respawns before winning. Placed by
// Scripts/Unreal/ai/setup_prologue_ai.py at the turnstile (local +X along the gate line, +Y = street side). Owner: R3 AI.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AI/KochEnemyTypes.h"
#include "KochGateEncounter.generated.h"

class AKochEnemyCharacter;
class APawn;
class UBoxComponent;
class UKochAwarenessComponent;
class UPointLightComponent;
class USoundAttenuation;
class USoundBase;
class UPrimitiveComponent;

UENUM(BlueprintType)
enum class EKochGateState : uint8
{
	Idle,        // guard at his post, turnstile waiting
	Refused,     // turnstile just buzzed
	Approach,    // guard walks out to the player
	Questioning, // guard asks his lines; the player must act
	Failed,      // guard draws and fights
	Won          // passage open
};

UCLASS()
class KOCHSIMULATOR_API AKochGateEncounter : public AActor
{
	GENERATED_BODY()

public:
	AKochGateEncounter();

	UFUNCTION(BlueprintPure, Category = "Koch|Gate")
	EKochGateState GetEncounterState() const { return State; }

	AKochEnemyCharacter* GetGuard() const { return Guard.Get(); }

	/** Save restore past the gate (UKochSaveSubsystem): no guard, passage open, green light; no sound, line or story event. */
	void RestoreWon();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void HandleTriggerOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Gate")
	TObjectPtr<USceneComponent> Root;

	/** The player stepping in here (street side of the turnstile) is refused. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Gate")
	TObjectPtr<UBoxComponent> RefuseTrigger;

	/** Invisible wall along the gate line (no jumping the turnstile); off once the passage opens. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Gate")
	TObjectPtr<UBoxComponent> PassageBlocker;

	/** Status lamp on the turnstile: red = refused, green = open. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Gate")
	TObjectPtr<UPointLightComponent> StatusLight;

	/** Where the guard waits (his booth door). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Gate")
	TObjectPtr<USceneComponent> GuardPost;

	/** Guard Blueprint (Azamat's MetaHuman guard with the pistol). */
	UPROPERTY(EditAnywhere, Category = "Koch|Gate")
	TSubclassOf<AKochEnemyCharacter> GuardClass;

	/** Level actors that block the way (turnstile): their collision is switched off when the passage opens. */
	UPROPERTY(EditAnywhere, Category = "Koch|Gate")
	TArray<TSoftObjectPtr<AActor>> PassageActors;

	/** Level stand-ins this encounter replaces (the idle placeholder guard): hidden without collision at start. */
	UPROPERTY(EditAnywhere, Category = "Koch|Gate")
	TArray<TSoftObjectPtr<AActor>> ReplacedActors;

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Sound")
	TObjectPtr<USoundBase> RefuseSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Sound")
	TObjectPtr<USoundBase> OpenSound;

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Sound")
	TObjectPtr<USoundAttenuation> SoundAttenuation;

	// Lines (TODO_LORE placeholders until the lore author writes them).

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Lines")
	FText TurnstileSpeaker;

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Lines")
	FText RefuseLine;

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Lines")
	FText GuardSpeaker;

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Lines")
	FText ApproachLine;

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Lines")
	TArray<FText> QuestionLines;

	/** Shown once when the player backs away during questioning. */
	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Lines")
	FText WarningLine;

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Lines")
	FText FailLine;

	/** Objective once the passage is open. */
	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Lines")
	FText WinObjective;

	// Timing and distances (s, cm). Distances to the player are measured from this actor (the turnstile).

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Tuning", meta = (ClampMin = 0, Units = "s"))
	float RefuseToApproachDelay = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Tuning", meta = (ClampMin = 0.5, Units = "s"))
	float LineInterval = 3.5f;

	/** After the last question: this long without an answer (an attack) and he loses patience. */
	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Tuning", meta = (ClampMin = 0, Units = "s"))
	float Patience = 5.0f;

	/** The guard stops this far from the player. */
	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Tuning", meta = (ClampMin = 50, Units = "cm"))
	float QuestionDistance = 200.0f;

	/** Questioning starts at the latest this long after he set off (he keeps walking over meanwhile). */
	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Tuning", meta = (ClampMin = 1, Units = "s"))
	float ApproachTimeout = 15.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Tuning", meta = (ClampMin = 0, Units = "cm"))
	float WarnDistance = 450.0f;

	/** Walking this far from the turnstile while questioned = fail. */
	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Tuning", meta = (ClampMin = 0, Units = "cm"))
	float FailDistance = 750.0f;

	/** Leaving this far before he reaches you: he goes back to his post and the turnstile re-arms. */
	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Tuning", meta = (ClampMin = 0, Units = "cm"))
	float GiveUpDistance = 1500.0f;

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Tuning", meta = (ClampMin = 0, Units = "cm/s"))
	float GuardWalkSpeed = 150.0f;

	/** Time from the fail line to his first shot by difficulty: the player's window to act. */
	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Tuning")
	TMap<EKochDifficulty, float> DrawDelay;

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Light")
	FLinearColor RefuseColor = FLinearColor(1.0f, 0.04f, 0.02f);

	UPROPERTY(EditAnywhere, Category = "Koch|Gate|Light")
	FLinearColor OpenColor = FLinearColor(0.05f, 1.0f, 0.15f);

private:
	void Update();
	void SetState(EKochGateState NewState);
	void SpawnGuard();
	void DestroyGuard();
	void Fail();
	void DrawAndEngage();
	void Win(bool bLoud);
	void Incapacitate();
	/** Keeps the guard on a spot QuestionDistance in front of the player, in his view, retrying failed moves; faces him once stopped. */
	void FollowPlayer(const APawn& Player, double Now);
	FVector PickApproachSpot(const APawn& Player, const AKochEnemyCharacter& CurrentGuard) const;
	void ResetApproach();
	void SetLight(const FLinearColor& Color, bool bOn);
	void SetPassageOpen(bool bOpen);
	void Say(const FText& Speaker, const FText& Line);
	void PlayGateSound(USoundBase* Sound) const;
	void ResetEncounter();
	APawn* GetPlayer() const;
	static bool IsGunDamage(const AActor* Causer);

	void HandleGuardDamaged(AKochEnemyCharacter* Enemy, float Damage, AController* DamageInstigator, AActor* Causer);
	void HandleGuardProvoked(UKochAwarenessComponent* Source, const FVector& NoiseLocation);
	void HandlePlayerRespawned(APawn* NewPawn);

	TWeakObjectPtr<AKochEnemyCharacter> Guard;
	EKochGateState State = EKochGateState::Idle;
	double StateStartTime = 0.0;
	double NextLineTime = 0.0;
	int32 LineIndex = 0;
	bool bWarned = false;
	bool bLastHitByGun = false;
	bool bIncapacitated = false;
	/** Won by a save restore: the turnstile may stream in later, so Update keeps its collision off. */
	bool bRestoredWon = false;
	FVector ApproachSpot = FVector::ZeroVector;
	FVector ApproachSpotPlayerLocation = FVector::ZeroVector;
	bool bHasApproachSpot = false;
	double NextMoveRetryTime = 0.0;
	FTimerHandle UpdateTimer;
	FTimerHandle DrawTimer;
	FDelegateHandle RespawnHandle;
};
