// See KochMenuPlayerController.h.

#include "UI/KochMenuPlayerController.h"
#include "UI/KochGameUserSettings.h"
#include "UI/KochMainMenuWidget.h"
#include "Camera/CameraActor.h"
#include "EngineUtils.h"

void AKochMenuPlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocalPlayerController())
	{
		return;
	}

	UKochGameUserSettings::Get()->ApplyKochSettings(this);

	for (TActorIterator<ACameraActor> It(GetWorld()); It; ++It)
	{
		SetViewTarget(*It);
		break;
	}

	Menu = CreateWidget<UKochMainMenuWidget>(this, UKochMainMenuWidget::StaticClass());
	Menu->AddToViewport(0);

	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Menu->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
	SetShowMouseCursor(true);
	Menu->FocusDefault(); // keyboard and gamepad start on Play
}
