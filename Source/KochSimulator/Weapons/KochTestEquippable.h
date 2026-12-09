// Minimal IKochEquippable for testing the inventory until the real knife and pepper spray exist: a small box in the
// right hand that logs and plays an optional sound on use. Not for the shipped game (Tool slot by default).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Player/KochEquippable.h"
#include "KochTestEquippable.generated.h"

class UStaticMeshComponent;
class USoundBase;

UCLASS()
class KOCHSIMULATOR_API AKochTestEquippable : public AActor, public IKochEquippable
{
	GENERATED_BODY()

public:

	AKochTestEquippable();

	//~Begin IKochEquippable
	virtual EKochItemSlot GetItemSlot() const override { return Slot; }
	virtual void OnEquipped(ACharacter* Holder) override;
	virtual void OnUnequipped() override;
	virtual void StartPrimaryUse() override;
	virtual void StopPrimaryUse() override;
	virtual float GetEquipTime() const override { return EquipTime; }
	//~End IKochEquippable

protected:

	UPROPERTY(VisibleAnywhere, Category="Components")
	TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY(EditAnywhere, Category="Item")
	EKochItemSlot Slot = EKochItemSlot::Tool;

	UPROPERTY(EditAnywhere, Category="Item", meta=(ClampMin=0, ClampMax=3, Units="s"))
	float EquipTime = 0.35f;

	/** First-person hand socket the box is held at. */
	UPROPERTY(EditAnywhere, Category="Item")
	FName HandSocket = FName("HandGrip_R");

	UPROPERTY(EditAnywhere, Category="Item")
	TObjectPtr<USoundBase> UseSound;

private:

	bool bInUse = false;
};
