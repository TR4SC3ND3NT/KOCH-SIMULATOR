// See KochNarrativeSubsystem.h.

#include "Narrative/KochNarrativeSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

UKochNarrativeSubsystem* UKochNarrativeSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UKochNarrativeSubsystem>() : nullptr;
}

bool UKochNarrativeSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochNarrativeSubsystem::SetObjective(const FText& NewObjective)
{
	if (!NewObjective.EqualTo(Objective))
	{
		Objective = NewObjective;
		OnObjectiveChanged.Broadcast(Objective);
	}
}

float UKochNarrativeSubsystem::ReadingTime(const FText& Line)
{
	return FMath::Clamp(1.0f + Line.ToString().Len() / 15.0f, 2.0f, 8.0f);
}

void UKochNarrativeSubsystem::ShowSubtitle(const FText& Speaker, const FText& Line, float Seconds)
{
	if (Seconds <= 0.0f)
	{
		Seconds = ReadingTime(Line);
	}
	OnSubtitle.Broadcast(Speaker, Line, Seconds);
}

void UKochNarrativeSubsystem::NotifyStoryEvent(FName EventName)
{
	OnStoryEvent.Broadcast(EventName);
}
