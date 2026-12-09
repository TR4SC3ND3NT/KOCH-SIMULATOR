// See KochNarrativeSubsystem.h.

#include "Narrative/KochNarrativeSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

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

void UKochNarrativeSubsystem::SetBossHealth(const FText& BossName, float Fraction)
{
	OnBossHealthChanged.Broadcast(BossName, FMath::Clamp(Fraction, 0.0f, 1.0f));
}

void UKochNarrativeSubsystem::HideBossHealth()
{
	OnBossHealthChanged.Broadcast(FText::GetEmpty(), -1.0f);
}

// testing aid for the HUD boss bar: "koch.BossHealth 0.4" shows it, "koch.BossHealth -1" hides it
static FAutoConsoleCommandWithWorldAndArgs KochBossHealthCommand(
	TEXT("koch.BossHealth"),
	TEXT("Shows the HUD boss bar at a fraction 0..1 (negative hides it), testing."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(World);
		const float Fraction = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 1.0f;
		if (Narrative && Fraction < 0.0f)
		{
			Narrative->HideBossHealth();
		}
		else if (Narrative)
		{
			Narrative->SetBossHealth(NSLOCTEXT("KochNarrative", "TestBoss", "TODO_LORE: boss name"), Fraction);
		}
	}));
