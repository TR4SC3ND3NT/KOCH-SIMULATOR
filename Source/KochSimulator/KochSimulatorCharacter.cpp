// Copyright Epic Games, Inc. All Rights Reserved.

#include "KochSimulatorCharacter.h"
#include "Animation/AnimInstance.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EnhancedInputComponent.h"
#include "InputActionValue.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "KochSimulator.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "Engine/World.h"

AKochSimulatorCharacter::AKochSimulatorCharacter()
{
	// Set size for collision capsule
	GetCapsuleComponent()->InitCapsuleSize(55.f, 96.0f);
	
	// Create the first person mesh that will be viewed only by this character's owner
	FirstPersonMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("First Person Mesh"));

	FirstPersonMesh->SetupAttachment(GetMesh());
	FirstPersonMesh->SetOnlyOwnerSee(true);
	FirstPersonMesh->FirstPersonPrimitiveType = EFirstPersonPrimitiveType::FirstPerson;
	FirstPersonMesh->SetCollisionProfileName(FName("NoCollision"));

	// Create the Camera Component	
	FirstPersonCameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("First Person Camera"));
	FirstPersonCameraComponent->SetupAttachment(FirstPersonMesh, FName("head"));
	FirstPersonCameraComponent->SetRelativeLocationAndRotation(FVector(-2.8f, 5.89f, 0.0f), FRotator(0.0f, 90.0f, -90.0f));
	FirstPersonCameraComponent->bUsePawnControlRotation = true;
	FirstPersonCameraComponent->bEnableFirstPersonFieldOfView = true;
	FirstPersonCameraComponent->bEnableFirstPersonScale = true;
	FirstPersonCameraComponent->FirstPersonFieldOfView = 70.0f;
	FirstPersonCameraComponent->FirstPersonScale = 0.6f;

	// configure the character comps
	GetMesh()->SetOwnerNoSee(true);
	GetMesh()->FirstPersonPrimitiveType = EFirstPersonPrimitiveType::WorldSpaceRepresentation;

	GetCapsuleComponent()->SetCapsuleSize(34.0f, 96.0f);

	// Configure character movement
	GetCharacterMovement()->BrakingDecelerationFalling = 1500.0f;
	GetCharacterMovement()->AirControl = 0.5f;
}

void AKochSimulatorCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{	
	// Set up action bindings
	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		// Jumping
		EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &AKochSimulatorCharacter::DoJumpStart);
		EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Completed, this, &AKochSimulatorCharacter::DoJumpEnd);

		// Moving
		EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AKochSimulatorCharacter::MoveInput);

		// Walking / crouching (hold)
		if (WalkAction)
		{
			EnhancedInputComponent->BindAction(WalkAction, ETriggerEvent::Started, this, &AKochSimulatorCharacter::DoWalkStart);
			EnhancedInputComponent->BindAction(WalkAction, ETriggerEvent::Completed, this, &AKochSimulatorCharacter::DoWalkEnd);
		}
		if (CrouchAction)
		{
			EnhancedInputComponent->BindAction(CrouchAction, ETriggerEvent::Started, this, &AKochSimulatorCharacter::DoCrouchStart);
			EnhancedInputComponent->BindAction(CrouchAction, ETriggerEvent::Completed, this, &AKochSimulatorCharacter::DoCrouchEnd);
		}

		// Looking/Aiming
		EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &AKochSimulatorCharacter::LookInput);
		EnhancedInputComponent->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &AKochSimulatorCharacter::LookInput);
	}
	else
	{
		UE_LOG(LogKochSimulator, Error, TEXT("'%s' Failed to find an Enhanced Input Component! This template is built to use the Enhanced Input system. If you intend to use the legacy system, then you will need to update this C++ file."), *GetNameSafe(this));
	}
}


void AKochSimulatorCharacter::MoveInput(const FInputActionValue& Value)
{
	// get the Vector2D move axis
	FVector2D MovementVector = Value.Get<FVector2D>();

	// pass the axis values to the move input
	DoMove(MovementVector.X, MovementVector.Y);

}

void AKochSimulatorCharacter::LookInput(const FInputActionValue& Value)
{
	// get the Vector2D look axis
	FVector2D LookAxisVector = Value.Get<FVector2D>();

	// pass the axis values to the aim input
	DoAim(LookAxisVector.X, LookAxisVector.Y);

}

void AKochSimulatorCharacter::DoAim(float Yaw, float Pitch)
{
	if (GetController())
	{
		// pass the rotation inputs
		AddControllerYawInput(Yaw);
		AddControllerPitchInput(Pitch);
	}
}

void AKochSimulatorCharacter::DoMove(float Right, float Forward)
{
	if (GetController())
	{
		// pass the move inputs
		AddMovementInput(GetActorRightVector(), Right);
		AddMovementInput(GetActorForwardVector(), Forward);
	}
}

void AKochSimulatorCharacter::DoJumpStart()
{
	// pass Jump to the character
	Jump();
}

void AKochSimulatorCharacter::DoJumpEnd()
{
	// pass StopJumping to the character
	StopJumping();
}

void AKochSimulatorCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();

	const APlayerController* PC = Cast<APlayerController>(Controller);
	if (!PC || !PC->IsLocalController())
	{
		return; // AI pawns keep their own movement tuning
	}

	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (RunSpeed <= 0.0f)
	{
		RunSpeed = Move->MaxWalkSpeed;
	}
	Move->MaxWalkSpeedCrouched = RunSpeed * CrouchSpeedScale;
	Move->GetNavAgentPropertiesRef().bCanCrouch = true;

	if (MovementMappingContext)
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			Subsystem->AddMappingContext(MovementMappingContext, 1);
		}
	}
}

void AKochSimulatorCharacter::DoWalkStart()
{
	if (RunSpeed > 0.0f)
	{
		bWalking = true;
		ApplyMoveSpeeds();
	}
}

void AKochSimulatorCharacter::DoWalkEnd()
{
	if (RunSpeed > 0.0f)
	{
		bWalking = false;
		ApplyMoveSpeeds();
	}
}

void AKochSimulatorCharacter::ApplySlow(float Scale, float Duration)
{
	if (RunSpeed <= 0.0f)
	{
		return; // only locally controlled players capture a run speed
	}
	SlowScale = FMath::Clamp(Scale, 0.05f, 1.0f);
	ApplyMoveSpeeds();
	GetWorldTimerManager().SetTimer(SlowTimer, this, &AKochSimulatorCharacter::EndSlow, Duration, false);
}

void AKochSimulatorCharacter::EndSlow()
{
	SlowScale = 1.0f;
	ApplyMoveSpeeds();
}

void AKochSimulatorCharacter::ApplyMoveSpeeds()
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = RunSpeed * (bWalking ? WalkSpeedScale : 1.0f) * SlowScale;
	Move->MaxWalkSpeedCrouched = RunSpeed * CrouchSpeedScale * SlowScale;
}

void AKochSimulatorCharacter::DoCrouchStart()
{
	Crouch();
}

void AKochSimulatorCharacter::DoCrouchEnd()
{
	UnCrouch();
}
