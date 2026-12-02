// Holds the game difficulty for the whole session (set by the menu, read by enemies and the squad subsystem).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "KochEnemyTypes.h"
#include "KochDifficultySubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FKochDifficultyChanged, EKochDifficulty, NewDifficulty);

UCLASS(config = Game)
class KOCHSIMULATOR_API UKochDifficultySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** Applies a difficulty picked with the console command "koch.Difficulty easy|medium|hard" (until the menu exists). */
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	UFUNCTION(BlueprintPure, Category = "Koch|Difficulty")
	EKochDifficulty GetDifficulty() const { return Difficulty; }

	/** Applies immediately: living enemies re-tune, the squad restarts its phase schedule. */
	UFUNCTION(BlueprintCallable, Category = "Koch|Difficulty")
	void SetDifficulty(EKochDifficulty NewDifficulty);

	UPROPERTY(BlueprintAssignable, Category = "Koch|Difficulty")
	FKochDifficultyChanged OnDifficultyChanged;

	/** Medium if there is no game instance (editor previews, tests). */
	static EKochDifficulty GetCurrent(const UObject* WorldContext);
	static UKochDifficultySubsystem* Get(const UObject* WorldContext);

private:
	/** Starting difficulty when the console did not pick one (Game ini, DefaultDifficulty=Hard). */
	UPROPERTY(config)
	EKochDifficulty DefaultDifficulty = EKochDifficulty::Medium;

	EKochDifficulty Difficulty = EKochDifficulty::Medium;
};
