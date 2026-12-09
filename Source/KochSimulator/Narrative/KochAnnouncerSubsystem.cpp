// See KochAnnouncerSubsystem.h.

#include "Narrative/KochAnnouncerSubsystem.h"
#include "Narrative/KochInkDialogue.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Narrative/KochStoryFlowSubsystem.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	constexpr double AnnouncerKnotCooldown = 25.0;   // s before the same knot may play again (alert flicker)
	constexpr float AnnouncerAmbientMin = 80.0f;     // s between ambient PA lines while calm
	constexpr float AnnouncerAmbientMax = 140.0f;
	constexpr float AnnouncerRadioAfterPa = 6.0f;    // s from the alarm PA to the radio call-out
	constexpr float AnnouncerGateCheckDelay = 9.0f;  // s after the gate falls before the radio asks for the gate guard
	const FName AnnouncerGateWon(TEXT("Gate.Won"));
	const FName AnnouncerPrologueEnd(TEXT("Prologue.End"));
}

bool UKochAnnouncerSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochAnnouncerSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	bActive = UKochStoryFlowSubsystem::IsPrologueWorld(InWorld);
	if (!bActive)
	{
		return;
	}
	if (UKochAlertSubsystem* AlertSubsystem = UKochAlertSubsystem::Get(&InWorld))
	{
		AlertSubsystem->OnAlertChanged.AddUniqueDynamic(this, &UKochAnnouncerSubsystem::HandleAlert);
		Alert = AlertSubsystem->GetAlertLevel();
	}
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(&InWorld))
	{
		Narrative->OnStoryEvent.AddUniqueDynamic(this, &UKochAnnouncerSubsystem::HandleStoryEvent);
	}
	ScheduleAmbient();
}

void UKochAnnouncerSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearAllTimersForObject(this);
		if (UKochAlertSubsystem* AlertSubsystem = UKochAlertSubsystem::Get(World))
		{
			AlertSubsystem->OnAlertChanged.RemoveDynamic(this, &UKochAnnouncerSubsystem::HandleAlert);
		}
		if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(World))
		{
			Narrative->OnStoryEvent.RemoveDynamic(this, &UKochAnnouncerSubsystem::HandleStoryEvent);
		}
	}
	Super::Deinitialize();
}

void UKochAnnouncerSubsystem::HandleAlert(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel)
{
	Alert = NewLevel;
	switch (NewLevel)
	{
	case EKochAlertLevel::Suspicious:
		Play(TEXT("radio_suspicious"), false);
		break;
	case EKochAlertLevel::Alarm:
		if (Play(TEXT("pa_alarm"), true))
		{
			PlayDelayed(TEXT("radio_alarm"), AnnouncerRadioAfterPa);
		}
		break;
	case EKochAlertLevel::Search:
		Play(TEXT("radio_search"), true);
		break;
	case EKochAlertLevel::Calm:
		if (OldLevel == EKochAlertLevel::Alarm || OldLevel == EKochAlertLevel::Search)
		{
			Play(TEXT("pa_all_clear"), false);
		}
		break;
	}
}

void UKochAnnouncerSubsystem::HandleStoryEvent(FName EventName)
{
	if (EventName == AnnouncerGateWon)
	{
		PlayDelayed(TEXT("radio_gate_check"), AnnouncerGateCheckDelay);
	}
	else if (EventName == AnnouncerPrologueEnd)
	{
		bActive = false;
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearAllTimersForObject(this);
		}
	}
}

bool UKochAnnouncerSubsystem::Play(const FString& Knot, bool bInterrupt)
{
	const UKochStoryFlowSubsystem* Flow = UKochStoryFlowSubsystem::Get(this);
	UKochInkDialogue* Dialogue = Flow ? Flow->GetDialogue() : nullptr;
	const UWorld* World = GetWorld();
	if (!bActive || !Dialogue || !World || !Dialogue->HasKnot(Knot) || (!bInterrupt && Dialogue->IsPlaying()))
	{
		return false;
	}
	const double Now = World->GetTimeSeconds();
	if (const double* Last = LastPlayed.Find(Knot); Last && Now - *Last < AnnouncerKnotCooldown)
	{
		return false;
	}
	if (!Dialogue->PlayKnot(Knot))
	{
		return false;
	}
	LastPlayed.Add(Knot, Now);
	return true;
}

void UKochAnnouncerSubsystem::PlayDelayed(const FString& Knot, float Seconds)
{
	if (UWorld* World = GetWorld())
	{
		PendingKnot = Knot;
		World->GetTimerManager().SetTimer(PendingTimer, this, &UKochAnnouncerSubsystem::PlayPending, Seconds, false);
	}
}

void UKochAnnouncerSubsystem::PlayPending()
{
	Play(PendingKnot, false);
	PendingKnot.Reset();
}

void UKochAnnouncerSubsystem::ScheduleAmbient()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(AmbientTimer, this, &UKochAnnouncerSubsystem::PlayAmbient,
			FMath::FRandRange(AnnouncerAmbientMin, AnnouncerAmbientMax), false);
	}
}

void UKochAnnouncerSubsystem::PlayAmbient()
{
	// corporate PA only while nothing is happening; Ink shuffles the lines
	if (Alert == EKochAlertLevel::Calm)
	{
		Play(TEXT("pa_ambient"), false);
	}
	if (bActive)
	{
		ScheduleAmbient();
	}
}
