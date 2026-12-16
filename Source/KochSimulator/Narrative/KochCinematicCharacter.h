// A character for cutscenes only: builds a full body from a look asset (UKochHeroAppearance: MetaHuman body, face,
// outfit, watch) plus an optional prop on a socket (the guitar case on his back). Sequencer animates the body (root) with
// skeletal animation tracks; face and outfit follow it. Used as a spawnable in the LS_* cutscenes, so the hero seen in
// third person is the same MetaHuman the player is in first person. Owner: R2 characters.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KochCinematicCharacter.generated.h"

class UAnimSequenceBase;
class UKochHeroAppearance;
class USkeletalMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS(Blueprintable)
class KOCHSIMULATOR_API AKochCinematicCharacter : public AActor
{
	GENERATED_BODY()

public:
	AKochCinematicCharacter();

	virtual void OnConstruction(const FTransform& Transform) override;

	USkeletalMeshComponent* GetBody() const { return Body; }

protected:
	virtual void BeginPlay() override;

	/** Root (so Sequencer's animation track on the actor binding drives this mesh, single-node mode). Feet at the actor
	 *  origin; a MetaHuman faces the actor's +Y, so a sequence keys the actor's yaw as facing - 90. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Cinematic")
	TObjectPtr<USkeletalMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Cinematic")
	TObjectPtr<USkeletalMeshComponent> Face;

	/** Outfit pieces in DA order (jacket, trousers, shoes...); unused ones stay empty. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Cinematic")
	TArray<TObjectPtr<USkeletalMeshComponent>> OutfitParts;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Cinematic")
	TObjectPtr<UStaticMeshComponent> Watch;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Koch|Cinematic")
	TObjectPtr<UStaticMeshComponent> Prop;

	/** Look of this character; default: the hero (DA_Hero). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Cinematic")
	TSoftObjectPtr<UKochHeroAppearance> Appearance;

	/** Played when no Sequencer track drives the body (before his first clip, or in the editor viewport). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Cinematic")
	TObjectPtr<UAnimSequenceBase> IdleAnimation;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Cinematic|Prop")
	TObjectPtr<UStaticMesh> PropMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Cinematic|Prop")
	FName PropSocket = TEXT("spine_05");

	/** Prop placement in the body mesh's space at its reference pose (cm, degrees; feet at 0, MetaHuman +Y = forward);
	 *  it is then bound to PropSocket keeping that placement. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Koch|Cinematic|Prop")
	FTransform PropTransform;

private:
	void ApplyAppearance();
};
