// The hero's guitar case, worn on his back with the rifle hidden inside. Seen in third person and in the player's own
// shadow, never in the first-person view (world-space representation). Owner: AShooterCharacter; UKochInventoryComponent
// opens it for the rifle's first draw and closes it when the rifle is packed back.
// TODO_LORE: the case's look and story (brand, stickers, wear, where it comes from).

#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "KochGuitarCaseComponent.generated.h"

class USoundBase;

UCLASS(ClassGroup=(Koch), meta=(BlueprintSpawnableComponent))
class KOCHSIMULATOR_API UKochGuitarCaseComponent : public UStaticMeshComponent
{
	GENERATED_BODY()

public:

	UKochGuitarCaseComponent();

	/** Unzips the case (sound); the rifle can come out after GetOpenTime(). */
	void PlayOpen();

	/** Zips it shut over the rifle; done after GetCloseTime(). */
	void PlayClose();

	float GetOpenTime() const { return OpenTime; }
	float GetCloseTime() const { return CloseTime; }

protected:

	virtual void BeginPlay() override;

	/** Where the case sits, in the owner's actor space (X forward, Z up, cm, from the capsule centre). Mesh origin = case centre, long axis Z. */
	UPROPERTY(EditAnywhere, Category="Guitar Case")
	FTransform BackTransform;

	/** Body bone the case follows (UE5 mannequin upper spine); a missing bone attaches to the mesh root. */
	UPROPERTY(EditAnywhere, Category="Guitar Case")
	FName AttachBone = FName("spine_05");

	/** Seconds from the slot key until the rifle starts to come out: swing the case round, unzip, reach in. */
	UPROPERTY(EditAnywhere, Category="Guitar Case", meta=(ClampMin=0, ClampMax=3, Units="s"))
	float OpenTime = 0.8f;

	/** Seconds to zip it back over the rifle. */
	UPROPERTY(EditAnywhere, Category="Guitar Case", meta=(ClampMin=0, ClampMax=3, Units="s"))
	float CloseTime = 0.7f;

	UPROPERTY(EditAnywhere, Category="Guitar Case")
	TObjectPtr<USoundBase> OpenSound;

	UPROPERTY(EditAnywhere, Category="Guitar Case")
	TObjectPtr<USoundBase> CloseSound;

private:

	void PlayAtCase(USoundBase* Sound) const;
};
