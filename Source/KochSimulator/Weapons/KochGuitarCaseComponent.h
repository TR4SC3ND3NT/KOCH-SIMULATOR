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

	/** Swings the case round and unzips it (sound); the rifle can come out after GetOpenTime(). */
	void PlayOpen();

	/** The rifle slides out of the opened case into the hands (sound); in hand after GetPullTime(). */
	void PlayPull();

	/** The rifle goes back into the case (sound); inside after GetStowTime(). */
	void PlayStow();

	/** Zips it shut over the rifle and swings it back (sound); done after GetCloseTime(). */
	void PlayClose();

	float GetOpenTime() const { return OpenTime; }
	float GetPullTime() const { return PullTime; }
	float GetStowTime() const { return StowTime; }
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

	/** Seconds from the opened case to the rifle in the hold (out of the top, stock first, pitched up). */
	UPROPERTY(EditAnywhere, Category="Guitar Case", meta=(ClampMin=0.1, ClampMax=3, Units="s"))
	float PullTime = 0.6f;

	/** Seconds from the hold to the rifle back inside the case. */
	UPROPERTY(EditAnywhere, Category="Guitar Case", meta=(ClampMin=0.1, ClampMax=3, Units="s"))
	float StowTime = 0.55f;

	/** Foley timed to the first-person case sequence (Scripts/Unreal/weapons/make_gun_audio.py "case"): swing round +
	 *  unzip + hand in (OpenTime), rifle out (PullTime), rifle in (StowTime), zip + swing back (CloseTime). A missing
	 *  one falls back to OpenSound / CloseSound (open, close) or silence. */
	UPROPERTY(EditAnywhere, Category="Guitar Case")
	TSoftObjectPtr<USoundBase> OpenSequenceSound;

	UPROPERTY(EditAnywhere, Category="Guitar Case")
	TSoftObjectPtr<USoundBase> PullSound;

	UPROPERTY(EditAnywhere, Category="Guitar Case")
	TSoftObjectPtr<USoundBase> StowSound;

	UPROPERTY(EditAnywhere, Category="Guitar Case")
	TSoftObjectPtr<USoundBase> CloseSequenceSound;

	UPROPERTY(EditAnywhere, Category="Guitar Case")
	TObjectPtr<USoundBase> OpenSound;

	UPROPERTY(EditAnywhere, Category="Guitar Case")
	TObjectPtr<USoundBase> CloseSound;

private:

	void PlayAtCase(USoundBase* Sound) const;

	/** The sequence sounds, loaded at BeginPlay and held here (a soft pointer alone does not keep them loaded). */
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> LoadedOpen;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> LoadedPull;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> LoadedStow;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> LoadedClose;
};
