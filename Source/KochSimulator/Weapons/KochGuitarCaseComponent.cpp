// See KochGuitarCaseComponent.h.

#include "Weapons/KochGuitarCaseComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

UKochGuitarCaseComponent::UKochGuitarCaseComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	SetCollisionProfileName(FName("NoCollision"));
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);

	// the world-space body: hidden from the owner's camera but casting the owner's shadow (needed for VSM)
	SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::WorldSpaceRepresentation);
	CastShadow = true;

	// on the back, neck up behind the left shoulder: 22 cm behind the spine, centre at chest height, tilted ~12 degrees
	BackTransform = FTransform(FRotator(0.0, 0.0, -12.0), FVector(-22.0, 0.0, 34.0));
	auto Sound = [](const TCHAR* Path) { return TSoftObjectPtr<USoundBase>(FSoftObjectPath(Path)); };
	OpenSequenceSound = Sound(TEXT("/Game/KochSimulator/Weapons/Audio/SC_Case_Open.SC_Case_Open"));
	PullSound = Sound(TEXT("/Game/KochSimulator/Weapons/Audio/SC_Case_RifleOut.SC_Case_RifleOut"));
	StowSound = Sound(TEXT("/Game/KochSimulator/Weapons/Audio/SC_Case_RifleIn.SC_Case_RifleIn"));
	CloseSequenceSound = Sound(TEXT("/Game/KochSimulator/Weapons/Audio/SC_Case_Close.SC_Case_Close"));
}

void UKochGuitarCaseComponent::BeginPlay()
{
	Super::BeginPlay();

	LoadedOpen = OpenSequenceSound.LoadSynchronous();
	LoadedPull = PullSound.LoadSynchronous();
	LoadedStow = StowSound.LoadSynchronous();
	LoadedClose = CloseSequenceSound.LoadSynchronous();

	// placed in actor space, then attached to the spine keeping that placement, so it follows the body's animation
	// without depending on the bone's axis convention
	const AActor* Owner = GetOwner();
	USkeletalMeshComponent* Body = Cast<USkeletalMeshComponent>(GetAttachParent());
	if (!Owner || !Body)
	{
		return;
	}
	SetWorldTransform(BackTransform * Owner->GetActorTransform());
	const FName Bone = Body->DoesSocketExist(AttachBone) ? AttachBone : NAME_None;
	AttachToComponent(Body, FAttachmentTransformRules::KeepWorldTransform, Bone);
}

void UKochGuitarCaseComponent::PlayOpen()
{
	PlayAtCase(LoadedOpen ? LoadedOpen.Get() : OpenSound.Get());
}

void UKochGuitarCaseComponent::PlayPull()
{
	PlayAtCase(LoadedPull);
}

void UKochGuitarCaseComponent::PlayStow()
{
	PlayAtCase(LoadedStow);
}

void UKochGuitarCaseComponent::PlayClose()
{
	PlayAtCase(LoadedClose ? LoadedClose.Get() : CloseSound.Get());
}

void UKochGuitarCaseComponent::PlayAtCase(USoundBase* Sound) const
{
	if (!Sound)
	{
		return;
	}
	// the player handles the case in front of the chest (UKochTrueFirstPersonComponent): heard there, not from the back
	FVector Where = GetComponentLocation();
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (Pawn && Pawn->IsLocallyControlled())
	{
		FVector Eyes;
		FRotator View;
		Pawn->GetActorEyesViewPoint(Eyes, View);
		Where = Eyes + View.RotateVector(FVector(40.0, 0.0, -30.0));
	}
	UGameplayStatics::PlaySoundAtLocation(this, Sound, Where, FRotator::ZeroRotator, 1.0f, 1.0f, 0.0f, nullptr, nullptr, GetOwner());
}
