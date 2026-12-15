// What makes a kill land as an event: a 2-frame world freeze on the player's killing shot (a short slow-motion beat instead for
// headshots and dismemberment), a bone crunch on headshots, and a heavy body-fall layer. Called by AShooterNPC (kills) and UKochHitReactionComponent (body falls). One per world.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Combat/KochCombatTypes.h"
#include "KochKillFeel.generated.h"

class USoundBase;

UCLASS()
class KOCHSIMULATOR_API UKochKillFeelSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:

	/** A man went down (dead or dying). Freezes the world for FreezeSeconds when the local player did it; headshots crunch. */
	void OnKill(const AActor* Victim, const FKochDamageInfo& Info);

	/** The heavy layer of a body hitting the floor (on top of the reaction set's own fall sound). */
	void PlayBodyFall(const FVector& Location) const;

	/**
	 * A moment worth seeing (the player's headshot kill, a limb or head coming off): the world runs at BeatDilation for
	 * BeatSeconds of real time, at most once per BeatGap. Does nothing for anyone else's hit.
	 */
	void PlayBeat(const FKochDamageInfo& Info);

	static constexpr float BeatSeconds = 0.4f;
	static constexpr float BeatDilation = 0.3f;
	static constexpr double BeatGap = 4.0;

	/** Real seconds the world stands nearly still on a kill (~2 frames at 60 fps), and how slow it runs meanwhile. */
	static constexpr float FreezeSeconds = 0.035f;
	static constexpr float FreezeDilation = 0.05f;

	/** Real seconds between two freezes: a shotgun double kill or a spray through a crowd freezes once. */
	static constexpr double FreezeGap = 0.3;

protected:

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:

	void EndFreeze();

	/** Made by Scripts/Unreal/Combat/setup_kills.py (impacts); missing: silent. */
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> HeadshotCrunch;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> HeavyFall;

	FTimerHandle FreezeTimer;
	float SavedDilation = 1.0f;
	double NextFreezeTime = 0.0;
	double NextBeatTime = 0.0;
	bool bFrozen = false;
};
