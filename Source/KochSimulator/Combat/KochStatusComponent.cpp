// See KochStatusComponent.h.

#include "Combat/KochStatusComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"

const FName UKochStatusComponent::BlindedTag = FName("KochBlinded");
const FName UKochStatusComponent::DyingTag = FName("KochDying");
const FName UKochStatusComponent::SurrenderedTag = FName("KochSurrendered");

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
		World->GetTimerManager().ClearTimer(FinishableTimer);
	}
	Super::EndPlay(EndPlayReason);
}

void UKochStatusComponent::SetTag(FName Tag, bool bPresent) const
{
	if (bPresent)
	{
		GetOwner()->Tags.AddUnique(Tag);
	}
	else
	{
		GetOwner()->Tags.Remove(Tag);
	}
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
		SetTag(BlindedTag, true);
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

void UKochStatusComponent::SetFinishable(float Duration)
{
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (Duration <= 0.0f || (bFinishable && Timers.GetTimerRemaining(FinishableTimer) >= Duration))
	{
		return;
	}
	Timers.SetTimer(FinishableTimer, this, &UKochStatusComponent::EndFinishable, Duration, false);
	if (!bFinishable)
	{
		bFinishable = true;
		OnStatusChanged.Broadcast(this);
	}
}

void UKochStatusComponent::EndFinishable()
{
	bFinishable = false;
	OnStatusChanged.Broadcast(this);
}

void UKochStatusComponent::SetDisarmed(AActor* Weapon)
{
	if (DroppedWeapon.Get() == Weapon)
	{
		return;
	}
	DroppedWeapon = Weapon;
	if (Weapon)
	{
		OnWeaponDropped.Broadcast(this, Weapon);
	}
	OnStatusChanged.Broadcast(this);
}

void UKochStatusComponent::SetDowned(bool bNewDowned)
{
	if (bDowned != bNewDowned)
	{
		bDowned = bNewDowned;
		SetTag(DyingTag, bDowned);
		OnStatusChanged.Broadcast(this);
	}
}

void UKochStatusComponent::SetSurrendered(bool bNewSurrendered)
{
	if (bSurrendered != bNewSurrendered)
	{
		bSurrendered = bNewSurrendered;
		SetTag(SurrenderedTag, bSurrendered);
		OnStatusChanged.Broadcast(this);
	}
}

void UKochStatusComponent::ClearAll()
{
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.ClearTimer(BlindTimer);
	Timers.ClearTimer(StaggerTimer);
	Timers.ClearTimer(FinishableTimer);
	const bool bChanged = bBlinded || bStaggered || bFinishable || bDowned || bSurrendered || DroppedWeapon.IsValid();
	bBlinded = false;
	bStaggered = false;
	bFinishable = false;
	bDowned = false;
	bSurrendered = false;
	DroppedWeapon = nullptr;
	SetTag(BlindedTag, false);
	SetTag(DyingTag, false);
	SetTag(SurrenderedTag, false);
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
	SetTag(BlindedTag, false);
	OnStatusChanged.Broadcast(this);
}

void UKochStatusComponent::EndStagger()
{
	bStaggered = false;
	OnStatusChanged.Broadcast(this);
}
