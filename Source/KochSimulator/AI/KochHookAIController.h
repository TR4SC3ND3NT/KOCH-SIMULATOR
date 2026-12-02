// AI controller of AKochHookEnemy: senses for the awareness component and walks to its goal (ambush point, noise,
// search point). Stands still while the pawn hooks. No StateTree asset.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "KochHookAIController.generated.h"

UCLASS()
class KOCHSIMULATOR_API AKochHookAIController : public AAIController
{
	GENERATED_BODY()

public:
	AKochHookAIController();

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

private:
	void Think();

	FTimerHandle ThinkTimer;
	uint32 LastGoalSerial = 0;
	double LastMoveTime = 0.0;
	bool bStopped = false;
};
