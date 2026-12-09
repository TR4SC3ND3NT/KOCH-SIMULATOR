// Pepper spray (slot Tool): hold LMB to spray a ~3 m cone. Enemies whose face is in the cone are blinded for BlindTime
// (UKochStatusComponent: they cough, stop, cannot aim; a knife takedown then works from the front). Used by the inventory and koch.Equip.

#pragma once

#include "CoreMinimal.h"
#include "Combat/KochHandItem.h"
#include "KochPepperSpray.generated.h"

class UAudioComponent;
class UNiagaraSystem;
class USoundBase;

UCLASS()
class KOCHSIMULATOR_API AKochPepperSpray : public AKochHandItem
{
	GENERATED_BODY()

public:

	AKochPepperSpray();

	//~Begin IKochEquippable
	virtual void StartPrimaryUse() override;
	virtual void StopPrimaryUse() override;
	//~End IKochEquippable

	/** Seconds of spray left in the can. */
	float GetSprayLeft() const { return SprayLeft; }

protected:

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void UpdatePose(float DeltaSeconds) override;

	/** Reach of the stream (cm). */
	UPROPERTY(EditAnywhere, Category="Spray", meta=(ClampMin=50, Units="cm"))
	float Range = 320.0f;

	/** Half-angle of the cone (degrees). A face counts when any of it (~15 cm) is inside. */
	UPROPERTY(EditAnywhere, Category="Spray", meta=(ClampMin=1, ClampMax=45, Units="deg"))
	float ConeHalfAngle = 12.0f;

	/** Seconds an enemy stays blind after the last dose: long enough to spray, switch to the knife and take him down (~5 s in playtests). */
	UPROPERTY(EditAnywhere, Category="Spray", meta=(ClampMin=0.5, Units="s"))
	float BlindTime = 7.0f;

	/** Seconds of continuous spray in a full can. */
	UPROPERTY(EditAnywhere, Category="Spray", meta=(ClampMin=0.5, Units="s"))
	float Capacity = 8.0f;

	/** Seconds between cone checks and mist bursts while held. */
	UPROPERTY(EditAnywhere, Category="Spray", meta=(ClampMin=0.02, Units="s"))
	float SprayInterval = 0.08f;

	/** Where the mist leaves, in camera space (cm): the view model is drawn with its own FOV, so this is matched by eye. */
	UPROPERTY(EditAnywhere, Category="Spray")
	FVector NozzleOffset = FVector(38.0, 9.0, -9.0);

	/** One burst of mist per SprayInterval, X axis along the stream. */
	UPROPERTY(EditAnywhere, Category="Effects")
	TObjectPtr<UNiagaraSystem> MistSystem;

	/** Looping hiss while spraying. */
	UPROPERTY(EditAnywhere, Category="Effects")
	TObjectPtr<USoundBase> HissSound;

	/** Click of an empty can. */
	UPROPERTY(EditAnywhere, Category="Effects")
	TObjectPtr<USoundBase> EmptySound;

private:

	void SprayTick();
	void BlindTargets(const FVector& Eye, const FVector& Direction) const;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Hiss;

	FTimerHandle SprayTimer;
	float SprayLeft = 0.0f;
	float PressAlpha = 0.0f;
	bool bSpraying = false;
};
