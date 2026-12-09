// Interaction prompt logic: looks where the player looks and shows "E  <action>" for what can be used, and runs it on E.
// What can be used: a passive KOCH staff member (talk), an IKochInteractable (documents), or any actor tagged
// "Prompt:<text>". The speech lines are
// placeholders until the guard dialogue (Ink) exists. Used by AShooterPlayerController (key E) and the HUD widget.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochInteractionSubsystem.generated.h"

class UKochInteractionWidget;
class APawn;

UCLASS()
class KOCHSIMULATOR_API UKochInteractionSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Uses what the prompt shows (call on E). */
	void Interact();

	static UKochInteractionSubsystem* Get(const UObject* WorldContext);

	/** E pressed on a "Prompt:" actor: (target, the player's pawn). Weapon pickups listen here. */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FKochInteractDelegate, AActor*, APawn*);
	FKochInteractDelegate OnInteract;

	/** How far the player can reach (cm). */
	UPROPERTY(EditAnywhere, Category = "Koch|Interaction")
	float Reach = 260.0f;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	/** The actor in reach and the prompt for it; null / empty when nothing can be used. */
	AActor* FindTarget(FText& OutPrompt) const;

	UPROPERTY(Transient)
	TObjectPtr<UKochInteractionWidget> Widget;

	TWeakObjectPtr<AActor> Target;
	int32 NextLine = 0;
};
