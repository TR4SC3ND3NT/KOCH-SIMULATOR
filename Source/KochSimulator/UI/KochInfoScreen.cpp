// See KochInfoScreen.h.

#include "UI/KochInfoScreen.h"
#include "UI/KochScreenWidget.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "KochInfoScreen"

namespace
{
	// cm: a 160 x 90 cm panel (1600 x 900 widget at 0.1 scale) in a 6 cm bezel, its lower edge 120 cm above the ground
	constexpr double InfoScreenWidth = 160.0;
	constexpr double InfoScreenHeight = 90.0;
	constexpr double InfoScreenLowerEdge = 120.0;
	constexpr double InfoScreenBezel = 4.0;
	constexpr double InfoScreenDepth = 6.0;
	const FLinearColor InfoScreenFrameColor(FColor(30, 31, 34));
}

AKochInfoScreen::AKochInfoScreen()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	Pole = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Pole"));
	Pole->SetupAttachment(RootComponent);
	Pole->SetStaticMesh(CubeFinder.Object);

	Bezel = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Bezel"));
	Bezel->SetupAttachment(RootComponent);
	Bezel->SetStaticMesh(CubeFinder.Object);

	// faces +X: rotate the actor so X points at the viewer
	Screen = CreateDefaultSubobject<UWidgetComponent>(TEXT("Screen"));
	Screen->SetupAttachment(RootComponent);
	Screen->SetWidgetSpace(EWidgetSpace::World);
	Screen->SetWidgetClass(UKochScreenWidget::StaticClass());
	Screen->SetDrawSize(FVector2D(1600.0, 900.0));
	Screen->SetRelativeScale3D(FVector(0.1));
	Screen->SetManuallyRedraw(true);
	Screen->SetTickWhenOffscreen(false);
	Screen->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Screen->SetCastShadow(false);

	Department = LOCTEXT("Department", "KOCH Security");
	Notices.Add(LOCTEXT("Notice1", "KOCH. Efficiency is loyalty."));
	Notices.Add(LOCTEXT("Notice2", "Staff: badges visible at all times."));
	Notices.Add(LOCTEXT("Notice3", "Visitors: face scan required at the turnstile."));
	AlarmNotice = LOCTEXT("AlarmNotice", "LOCKDOWN. All staff stay inside. Security only.");
}

void AKochInfoScreen::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	const double CentreZ = bKiosk ? InfoScreenLowerEdge + InfoScreenHeight * 0.5 : 0.0;
	Pole->SetVisibility(bKiosk);
	Pole->SetCollisionEnabled(bKiosk ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	Pole->SetRelativeLocation(FVector(-InfoScreenDepth * 0.5, 0.0, InfoScreenLowerEdge * 0.5));
	Pole->SetRelativeScale3D(FVector(0.12, 0.12, InfoScreenLowerEdge / 100.0));

	Bezel->SetRelativeLocation(FVector(-InfoScreenDepth * 0.5, 0.0, CentreZ));
	Bezel->SetRelativeScale3D(FVector(InfoScreenDepth, InfoScreenWidth + 2.0 * InfoScreenBezel, InfoScreenHeight + 2.0 * InfoScreenBezel) / 100.0);
	Screen->SetRelativeLocation(FVector(0.2, 0.0, CentreZ));

	for (UStaticMeshComponent* Mesh : { Pole.Get(), Bezel.Get() })
	{
		if (UMaterialInstanceDynamic* Tint = Mesh->CreateDynamicMaterialInstance(0))
		{
			Tint->SetVectorParameterValue(TEXT("Color"), InfoScreenFrameColor);
		}
	}
}

void AKochInfoScreen::BeginPlay()
{
	Super::BeginPlay();

	if (bKiosk && bSnapToGround)
	{
		const FVector Start = GetActorLocation() + FVector(0.0, 0.0, 150.0);
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(KochScreenSnap), false, this);
		if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Start - FVector(0.0, 0.0, 800.0), ECC_WorldStatic, Params))
		{
			SetActorLocation(Hit.ImpactPoint);
		}
	}

	if (UKochScreenWidget* Widget = Cast<UKochScreenWidget>(Screen->GetUserWidgetObject()))
	{
		Widget->SetDepartment(Department);
	}
	if (UKochAlertSubsystem* AlertSubsystem = UKochAlertSubsystem::Get(this))
	{
		AlertSubsystem->OnAlertChanged.AddUniqueDynamic(this, &AKochInfoScreen::HandleAlert);
		Alert = AlertSubsystem->GetAlertLevel();
	}
	HandleAlert(Alert, Alert);
	if (Notices.Num() > 1)
	{
		GetWorldTimerManager().SetTimer(CycleTimer, this, &AKochInfoScreen::ShowNextNotice, CycleSeconds, true);
	}
}

void AKochInfoScreen::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UKochAlertSubsystem* AlertSubsystem = UKochAlertSubsystem::Get(this))
	{
		AlertSubsystem->OnAlertChanged.RemoveDynamic(this, &AKochInfoScreen::HandleAlert);
	}
	GetWorldTimerManager().ClearAllTimersForObject(this);
	Super::EndPlay(EndPlayReason);
}

void AKochInfoScreen::HandleAlert(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel)
{
	Alert = NewLevel;
	if (Alert == EKochAlertLevel::Alarm)
	{
		GetWorldTimerManager().SetTimer(BlinkTimer, this, &AKochInfoScreen::Blink, 0.5f, true);
	}
	else
	{
		GetWorldTimerManager().ClearTimer(BlinkTimer);
		bBlinkOn = true;
	}
	Refresh();
}

void AKochInfoScreen::ShowNextNotice()
{
	if (Alert != EKochAlertLevel::Alarm && Notices.Num() > 0)
	{
		NoticeIndex = (NoticeIndex + 1) % Notices.Num();
		Refresh();
	}
}

void AKochInfoScreen::Blink()
{
	bBlinkOn = !bBlinkOn;
	Refresh();
}

void AKochInfoScreen::Refresh()
{
	UKochScreenWidget* Widget = Cast<UKochScreenWidget>(Screen->GetUserWidgetObject());
	if (!Widget)
	{
		return;
	}
	Widget->SetAlert(Alert);
	if (Alert == EKochAlertLevel::Alarm)
	{
		Widget->SetNotice(LOCTEXT("AlarmKicker", "SECURITY ALERT"), AlarmNotice);
	}
	else if (Notices.IsValidIndex(NoticeIndex))
	{
		Widget->SetNotice(LOCTEXT("NoticeKicker", "NOTICE"), Notices[NoticeIndex]);
	}
	Widget->SetBlinkOn(bBlinkOn);
	Screen->RequestRedraw();
}

#undef LOCTEXT_NAMESPACE
