// See KochAlertSubsystem.h.

#include "AI/KochAlertSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

namespace
{
	/** Search is a cooling-down Alarm, so it ranks between Suspicious and Alarm. */
	int32 AlertRank(EKochAlertLevel Level)
	{
		switch (Level)
		{
		case EKochAlertLevel::Suspicious: return 1;
		case EKochAlertLevel::Search:     return 2;
		case EKochAlertLevel::Alarm:      return 3;
		default:                          return 0;
		}
	}
}

UKochAlertSubsystem* UKochAlertSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UKochAlertSubsystem>() : nullptr;
}

bool UKochAlertSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochAlertSubsystem::RaiseAlert(EKochAlertLevel NewLevel, FVector Location, AActor* Source)
{
	LastLocation = Location;
	if (AlertRank(NewLevel) > AlertRank(Level))
	{
		SetAlertLevel(NewLevel);
	}
}

void UKochAlertSubsystem::SetAlertLevel(EKochAlertLevel NewLevel)
{
	if (NewLevel != Level)
	{
		const EKochAlertLevel OldLevel = Level;
		Level = NewLevel;
		OnAlertChanged.Broadcast(Level, OldLevel);
	}
}
