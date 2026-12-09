// A readable document in the world: a handwritten note, a KOCH memo or an email on a laptop. E reads it
// (UKochDocumentWidget, game paused). First read fires story event "Document.<DocumentId>" and a playtest-log row.
// Placed by Scripts/Unreal/story/place_story_props.py; text is TODO_LORE until written. Owner: R4 story.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UI/KochInteractable.h"
#include "KochDocumentPickup.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class EKochDocumentKind : uint8
{
	/** Handwritten note: plain paper, no header */
	Note,
	/** KOCH internal memo: letterhead, From / To / Date / Subject */
	Memo,
	/** KOCH Mail on a laptop screen */
	Email
};

USTRUCT(BlueprintType)
struct FKochDocument
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Koch|Document")
	EKochDocumentKind Kind = EKochDocumentKind::Memo;

	/** Subject line (memo, email) or the note's first line */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Koch|Document")
	FText Title;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Koch|Document")
	FText Sender;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Koch|Document")
	FText Recipient;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Koch|Document")
	FText Date;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Koch|Document", meta = (MultiLine = true))
	FText Body;
};

UCLASS()
class KOCHSIMULATOR_API AKochDocumentPickup : public AActor, public IKochInteractable
{
	GENERATED_BODY()

public:
	AKochDocumentPickup();

	//~ IKochInteractable
	virtual FText GetInteractPrompt() const override;
	virtual void Interact(APlayerController* Player) override;

	/** Story event suffix and playtest-log id ("Document.<DocumentId>"); None: no event. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Koch|Document")
	FName DocumentId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Koch|Document")
	FKochDocument Document;

	/** Drops onto the surface below at BeginPlay (placement scripts only know rough heights). */
	UPROPERTY(EditAnywhere, Category = "Koch|Document")
	bool bSnapToSurface = true;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Koch|Document")
	TObjectPtr<UStaticMeshComponent> Sheet;

	/** Laptop lid for emails (the sheet becomes the base) */
	UPROPERTY(VisibleAnywhere, Category = "Koch|Document")
	TObjectPtr<UStaticMeshComponent> Lid;

	UPROPERTY()
	TObjectPtr<UStaticMesh> PlaneMesh;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CubeMesh;

	bool bRead = false;
};
