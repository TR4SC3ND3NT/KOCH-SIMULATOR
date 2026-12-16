// Zombie mode of the KOCH enemies (koch.Zombies, on by default): every enemy's skin turns green; the regular guards also
// lose the gun and the squad tactics, shamble at the player once alerted and claw him up close. The boss, the specials, the
// hunter, the marksman (Donk) and the scripted gate guard keep their own fight and only turn green.
// Added at run time by AKochEnemyCharacter::BeginPlay. 0.2 s timer, no Tick. Owner: R3 AI; look R2.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "KochZombieComponent.generated.h"

class AKochEnemyCharacter;
class UAnimSequenceBase;
class UBlendSpace;
class USoundBase;

UCLASS()
class KOCHSIMULATOR_API UKochZombieComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	/** koch.Zombies: read when an enemy spawns. */
	static bool IsEnabled();

	/** Turns Enemy into a zombie (once). */
	static void Infect(AKochEnemyCharacter& Enemy);

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void TintSkin() const;
	void Think();
	/** First think step, when the spawner has tagged him: gun away, shambling locomotion. */
	void StartShambling();
	void Claw(APawn& Player);
	void LandClaw();
	void ResumeWalk();

	TWeakObjectPtr<AKochEnemyCharacter> Zombie;

	UPROPERTY(Transient)
	TObjectPtr<UBlendSpace> Locomotion;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> ClawClips;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> ClawSounds;

	FTimerHandle ThinkTimer;
	FTimerHandle ClawTimer;
	FTimerHandle WalkTimer;
	double NextClawTime = 0.0;
	double NextGroanTime = 0.0;
	double NextRepathTime = 0.0;
	bool bStarted = false;
	bool bShambler = false;
	bool bBrainStopped = false;
};
