// See KochStatusComponent.h.

#include "Combat/KochStatusComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"

const FName UKochStatusComponent::BlindedTag = FName("KochBlinded");

UKochStatusComponent::UKochStatusComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UKochStatusComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BlindTimer);
		World->GetTimerManager().ClearTimer(StaggerTimer);
	}
	Super::EndPlay(EndPlayReason);
}

void UKochStatusComponent::Blind(float Duration, AActor* Source)
{
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	BlindSource = Source;
	if (bBlinded && Timers.GetTimerRemaining(BlindTimer) >= Duration)
	{
		return;
	}

	Timers.SetTimer(BlindTimer, this, &UKochStatusComponent::EndBlind, FMath::Max(Duration, 0.05f), false);
	if (!bBlinded)
	{
		bBlinded = true;
		GetOwner()->Tags.AddUnique(BlindedTag);
		OnStatusChanged.Broadcast(this);
	}
}

void UKochStatusComponent::Stagger(float Duration)
{
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (Duration <= 0.0f || (bStaggered && Timers.GetTimerRemaining(StaggerTimer) >= Duration))
	{
		return;
	}

	Timers.SetTimer(StaggerTimer, this, &UKochStatusComponent::EndStagger, Duration, false);
	if (!bStaggered)
	{
		bStaggered = true;
		OnStatusChanged.Broadcast(this);
	}
}

void UKochStatusComponent::ClearAll()
{
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.ClearTimer(BlindTimer);
	Timers.ClearTimer(StaggerTimer);
	const bool bChanged = bBlinded || bStaggered;
	bBlinded = false;
	bStaggered = false;
	GetOwner()->Tags.Remove(BlindedTag);
	if (bChanged)
	{
		OnStatusChanged.Broadcast(this);
	}
}

float UKochStatusComponent::GetBlindTimeLeft() const
{
	return bBlinded ? GetWorld()->GetTimerManager().GetTimerRemaining(BlindTimer) : 0.0f;
}

void UKochStatusComponent::EndBlind()
{
	bBlinded = false;
	GetOwner()->Tags.Remove(BlindedTag);
	OnStatusChanged.Broadcast(this);
}

void UKochStatusComponent::EndStagger()
{
	bStaggered = false;
	OnStatusChanged.Broadcast(this);
}
