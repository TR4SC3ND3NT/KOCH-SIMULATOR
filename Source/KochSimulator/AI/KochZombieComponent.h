// Zombie mode of the KOCH enemies (koch.Zombies, on by default): every enemy's skin turns green, and every regular guard
// becomes one of twelve kinds (KochZombieKinds in the .cpp): walker, runner, leaper, screamer, bruiser, crawler, gunner,
// bomber, toxic, stalker, berserker, armoured. The kinds differ in speed, health, size, posture and one trick each, so a
// group is a problem to read and not a queue. The bosses, the specials, the hunter, the marksman (Donk) and the scripted
// gate guard keep their own fight and only turn green.
// Added at run time by AKochEnemyCharacter::BeginPlay. 0.1 s timer, no Tick. Owner: R3 AI; look R2.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "KochZombieComponent.generated.h"

class AAIController;
class AController;
class AKochEnemyCharacter;
class UAnimSequenceBase;
class UKochZombieAnimInstance;
class USoundBase;

UENUM()
enum class EKochZombieKind : uint8
{
	Walker, Runner, Leaper, Screamer, Bruiser, Crawler, Gunner, Bomber, Toxic, Stalker, Berserker, Armoured, Count
};

UCLASS()
class KOCHSIMULATOR_API UKochZombieComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	/** koch.Zombies: read when an enemy spawns. */
	static bool IsEnabled();

	/** Turns Enemy into a zombie (once). */
	static void Infect(AKochEnemyCharacter& Enemy);

	/** A loud fright for the player: stinger and a jolt of the view. At most one every ScareCooldown seconds in the world. */
	static bool Scare(const UObject* WorldContextObject, const FVector& From, float MaxDistance);

	/** The unarmed clip set on Body, through UKochZombieAnimInstance (also used by the giant). Null if the clips are missing. */
	static UKochZombieAnimInstance* SetUpBody(class USkeletalMeshComponent& Body);

	EKochZombieKind GetKind() const { return Kind; }

	/** Multiplies the lit skin of body and face. */
	void TintSkin(const FLinearColor& Colour);

	/** A boss with the guards' build and clothes (Donk) must stand out from his helpers: soaked in blood, pale skin. */
	void DressAsBoss();

	/**
	 * Takes off brows, beard, hair shadows and, with this chance, the hair: grooms are the dearest part of a crowd. The giant is
	 * shaved too: his hair floated off his head for moments.
	 */
	void ThinHair(float BaldShare);

	/** Screamed awake: faster for Seconds. */
	void Frenzy(float Seconds);

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Dirt and old blood over the outfit. */
	void SoilClothes();

	/** Multiplies the lit outfit by Overlay. */
	void CoverClothes(class UMaterialInterface* Overlay) const;
	void Think();
	/** First think step, when the spawner has tagged him: picks the kind, takes the gun away, sets body and speed. */
	void Turn();
	void SetSpeed(float Scale);
	void Claw(APawn& Player);
	void LandClaw();
	/** The kind's trick; true while it takes this step (no walking, no claw). */
	bool DoTrick(APawn& Player, float Distance, bool bSees, double Now);
	void Pounce(const APawn& Player);
	void EndPounce();
	void Scream(const APawn& Player);
	void Explode();
	void Hurt(APawn& Player, float Damage, float Push) const;
	bool PlayerLooksAtMe(const APawn& Player) const;
	void PlayVoice(const TCHAR* Name, float Volume, float Pitch) const;

	UFUNCTION()
	void HandleDeath();

	void HandleDamaged(AKochEnemyCharacter* Enemy, float Damage, AController* InstigatorController, AActor* Causer);

	TWeakObjectPtr<AKochEnemyCharacter> Zombie;

	UPROPERTY(Transient)
	TObjectPtr<UKochZombieAnimInstance> Anim;

	FTimerHandle ThinkTimer;
	FTimerHandle ClawTimer;
	FTimerHandle TrickTimer;
	EKochZombieKind Kind = EKochZombieKind::Walker;
	float BaseSpeed = 280.0f;
	float ClawDamage = 25.0f;
	double NextClawTime = 0.0;
	double NextGroanTime = 0.0;
	double NextRepathTime = 0.0;
	double NextTrickTime = 0.0;
	double BusyUntil = 0.0;         // a claw, a scream or a wind-up: he stands
	double FrenzyUntil = 0.0;
	double WatchedSince = -1.0;     // the stalker freezes under the player's eyes, but not for ever
	bool bTurned = false;
	bool bShambler = false;
	bool bBrainStopped = false;
	bool bPouncing = false;
	bool bRushing = false;
	bool bExploded = false;
};
