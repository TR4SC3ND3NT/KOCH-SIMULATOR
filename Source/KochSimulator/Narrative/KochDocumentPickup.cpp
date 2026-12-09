// See KochDocumentPickup.h.

#include "Narrative/KochDocumentPickup.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Narrative/KochPlaytestLog.h"
#include "UI/KochDocumentWidget.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "KochDocument"

namespace
{
	const FLinearColor DocumentPaperColor(FColor(226, 221, 206));
	const FLinearColor DocumentLaptopColor(FColor(38, 40, 44));
	const FName DocumentColorParameter(TEXT("Color")); // BasicShapeMaterial's tint
}

AKochDocumentPickup::AKochDocumentPickup()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneFinder(TEXT("/Engine/BasicShapes/Plane.Plane"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	// only the interaction sweep (Visibility) hits documents; the player walks over them
	auto SetupMesh = [](UStaticMeshComponent* Mesh)
	{
		Mesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Mesh->SetGenerateOverlapEvents(false);
		Mesh->SetCanEverAffectNavigation(false);
	};

	Sheet = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Sheet"));
	Sheet->SetupAttachment(RootComponent);
	PlaneMesh = PlaneFinder.Object;
	CubeMesh = CubeFinder.Object;
	Sheet->SetStaticMesh(PlaneMesh);
	SetupMesh(Sheet);

	Lid = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Lid"));
	Lid->SetupAttachment(RootComponent);
	Lid->SetStaticMesh(CubeMesh);
	SetupMesh(Lid);

	Document.Title = LOCTEXT("DefaultTitle", "TODO_LORE: document title");
	Document.Sender = LOCTEXT("DefaultFrom", "TODO_LORE: sender");
	Document.Recipient = LOCTEXT("DefaultTo", "TODO_LORE: recipient");
	Document.Body = LOCTEXT("DefaultBody", "TODO_LORE: document text.");
}

void AKochDocumentPickup::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	// sizes in cm: A4 sheet, or a 34 x 24 cm laptop with its lid tilted back 15 degrees
	const bool bLaptop = Document.Kind == EKochDocumentKind::Email;
	UStaticMesh* Plane = PlaneMesh;
	UStaticMesh* Cube = CubeMesh;
	if (bLaptop)
	{
		Sheet->SetStaticMesh(Cube);
		Sheet->SetRelativeLocation(FVector(0.0, 0.0, 0.9));
		Sheet->SetRelativeScale3D(FVector(0.24, 0.34, 0.018));
		Lid->SetVisibility(true);
		Lid->SetRelativeLocation(FVector(-12.0 - 3.0, 0.0, 1.8 + 11.0));
		Lid->SetRelativeRotation(FRotator(15.0, 0.0, 0.0));
		Lid->SetRelativeScale3D(FVector(0.012, 0.34, 0.23));
		Lid->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	}
	else
	{
		Sheet->SetStaticMesh(Plane);
		Sheet->SetRelativeLocation(FVector(0.0, 0.0, 0.2));
		Sheet->SetRelativeScale3D(FVector(0.21, 0.297, 1.0));
		Lid->SetVisibility(false);
		Lid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	if (UMaterialInstanceDynamic* Tint = Sheet->CreateDynamicMaterialInstance(0))
	{
		Tint->SetVectorParameterValue(DocumentColorParameter, bLaptop ? DocumentLaptopColor : DocumentPaperColor);
	}
	if (bLaptop)
	{
		if (UMaterialInstanceDynamic* Tint = Lid->CreateDynamicMaterialInstance(0))
		{
			Tint->SetVectorParameterValue(DocumentColorParameter, DocumentLaptopColor);
		}
	}
}

void AKochDocumentPickup::BeginPlay()
{
	Super::BeginPlay();
	if (bSnapToSurface)
	{
		const FVector Start = GetActorLocation() + FVector(0.0, 0.0, 60.0);
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(KochDocumentSnap), false, this);
		if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Start - FVector(0.0, 0.0, 600.0), ECC_WorldStatic, Params))
		{
			SetActorLocation(Hit.ImpactPoint);
		}
	}
}

FText AKochDocumentPickup::GetInteractPrompt() const
{
	switch (Document.Kind)
	{
	case EKochDocumentKind::Note: return LOCTEXT("ReadNote", "Read note");
	case EKochDocumentKind::Email: return LOCTEXT("ReadEmail", "Read email");
	default: return LOCTEXT("ReadMemo", "Read memo");
	}
}

void AKochDocumentPickup::Interact(APlayerController* Player)
{
	if (!Player || !UKochDocumentWidget::Open(Player, Document))
	{
		return;
	}
	if (!bRead)
	{
		bRead = true;
		if (UKochPlaytestLog* Log = UKochPlaytestLog::Get(this))
		{
			Log->LogEvent(TEXT("Document"), DocumentId.IsNone() ? Document.Title.ToString() : DocumentId.ToString());
		}
		if (!DocumentId.IsNone())
		{
			if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(this))
			{
				Narrative->NotifyStoryEvent(FName(*(TEXT("Document.") + DocumentId.ToString())));
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
