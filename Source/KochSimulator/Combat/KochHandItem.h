// Base of the player's non-gun hand items (AKochKnife, AKochPepperSpray): a first-person view model on the holder's camera
// with procedural draw/use motion, and the IKochEquippable hooks the inventory calls. Debug path outside the inventory:
// "koch.Equip Knife|Spray|None" spawns its own item and binds LMB; it never touches the inventory or the gun.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Player/KochEquippable.h"
#include "KochHandItem.generated.h"

class ACharacter;
class APlayerController;
class UCameraComponent;
class UStaticMeshComponent;
class UTexture2D;

UCLASS(Abstract)
class KOCHSIMULATOR_API AKochHandItem : public AActor, public IKochEquippable
{
	GENERATED_BODY()

public:

	AKochHandItem();

	//~Begin IKochEquippable
	virtual EKochItemSlot GetItemSlot() const override { return ItemSlot; }
	virtual void OnEquipped(ACharacter* Holder) override;
	virtual void OnUnequipped() override;
	virtual void StartPrimaryUse() override {}
	virtual void StopPrimaryUse() override {}
	virtual float GetEquipTime() const override { return EquipTime; }
	//~End IKochEquippable

	/** Ticks only while equipped: the view model is posed every frame. */
	virtual void Tick(float DeltaSeconds) override;

	/** Kill-feed icon of a kill made with this item (null: none). */
	UTexture2D* GetKillFeedIcon() const { return KillFeedIcon; }

	ACharacter* GetHolder() const { return Holder.Get(); }

	/** Skips the draw motion: the item is in view at once (quick melee). */
	void SnapIntoView() { DrawAlpha = 1.0f; }
	bool IsEquipped() const { return Holder.IsValid(); }

	/** Where the right fist closes on the item, in the view root's space (cm): X away from the palm, Z along the handle
	 *  toward the index finger. The first-person arms (UKochItemArmsAnimInstance) put the hand there. */
	const FTransform& GetHandGrip() const { return HandGrip; }
	USceneComponent* GetViewRoot() const { return ViewRoot; }

	/** "koch.Equip Knife|Spray|None" (debug): spawns and equips a separate item on the first local player and binds LMB to it. */
	static void HarnessEquip(const TArray<FString>& Args, UWorld* World);

protected:

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Subclasses animate here: set PoseLocation (cm) / PoseRotation (degrees), relative to RestOffset. DeltaSeconds is dilated during hit-stop. */
	virtual void UpdatePose(float DeltaSeconds) {}

	/** Eye location and view rotation of the holder (camera if any). */
	void GetHolderView(FVector& OutLocation, FRotator& OutRotation) const;

	APlayerController* GetHolderPlayerController() const;

	/** Attach point; the view model hangs under it at RestOffset. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Item")
	TObjectPtr<USceneComponent> ViewRoot;

	/** First-person view model, rendered with the first-person FOV like the guns. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Item")
	TObjectPtr<UStaticMeshComponent> ViewMesh;

	UPROPERTY(EditAnywhere, Category="Item")
	EKochItemSlot ItemSlot = EKochItemSlot::Melee;

	/** Draw time (s): the item rises into view over it. */
	UPROPERTY(EditAnywhere, Category="Item", meta=(ClampMin=0.05, Units="s"))
	float EquipTime = 0.35f;

	/** Resting place of the view model in camera space (cm, degrees): lower right, in reach. */
	UPROPERTY(EditAnywhere, Category="Item")
	FTransform RestOffset = FTransform(FRotator(0.0, 0.0, 0.0), FVector(34.0, 13.0, -15.0));

	/** See GetHandGrip. */
	UPROPERTY(EditAnywhere, Category="Item")
	FTransform HandGrip = FTransform::Identity;

	/** Amplitude of the idle breathing drift (cm). */
	UPROPERTY(EditAnywhere, Category="Item", meta=(ClampMin=0, Units="cm"))
	float IdleSway = 0.35f;

	UPROPERTY(EditAnywhere, Category="Item")
	TObjectPtr<UTexture2D> KillFeedIcon;

	/** Offsets the subclass sets in UpdatePose. */
	FVector PoseLocation = FVector::ZeroVector;
	FRotator PoseRotation = FRotator::ZeroRotator;

	TWeakObjectPtr<ACharacter> Holder;

	UPROPERTY(Transient)
	TObjectPtr<UCameraComponent> HolderCamera;

private:

	void BindHarnessInput(APlayerController* Controller);

	float DrawAlpha = 0.0f;
	float IdleTime = 0.0f;
	bool bHarnessInput = false;
};
