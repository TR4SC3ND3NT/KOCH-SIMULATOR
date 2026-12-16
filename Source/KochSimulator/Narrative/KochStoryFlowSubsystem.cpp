// See KochStoryFlowSubsystem.h.

#include "Narrative/KochStoryFlowSubsystem.h"
#include "Narrative/KochInkDialogue.h"
#include "Narrative/KochCinematicSubsystem.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Save/KochSaveSubsystem.h"
#include "UI/KochUISettings.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

#define LOCTEXT_NAMESPACE "KochStory"

namespace
{
	TAutoConsoleVariable<int32> CVarKochSkipIntro(
		TEXT("koch.SkipIntro"), 0,
		TEXT("1: the prologue starts without the intro card (testing)."),
		ECVF_Default);

	// testing aid: play the flow without the encounters, e.g. "koch.StoryEvent Gate.Refused"
	FAutoConsoleCommandWithWorldAndArgs KochStoryEventCommand(
		TEXT("koch.StoryEvent"),
		TEXT("Fires a story event through the narrative subsystem, e.g. koch.StoryEvent Gate.Refused (testing)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(World);
			if (Narrative && Args.Num() > 0)
			{
				Narrative->NotifyStoryEvent(FName(*Args[0]));
			}
		}));

	const FName StoryEventGateRefused(TEXT("Gate.Refused"));
	const FName StoryEventGateQuestioning(TEXT("Gate.Questioning"));
	const FName StoryEventGateWon(TEXT("Gate.Won"));
	const FName StoryEventGateFailed(TEXT("Gate.Failed"));
	const FName StoryEventAlarmRaised(TEXT("Alarm.Raised"));
	const FName StoryEventPrologueStart(TEXT("Prologue.Start"));
	const FName StoryEventPrologueEnd(TEXT("Prologue.End"));
}

UKochStoryFlowSubsystem* UKochStoryFlowSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UKochStoryFlowSubsystem>() : nullptr;
}

bool UKochStoryFlowSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

bool UKochStoryFlowSubsystem::IsBeat(FName EventName)
{
	return EventName == StoryEventPrologueStart || EventName == StoryEventGateRefused || EventName == StoryEventGateQuestioning
		|| EventName == StoryEventGateWon || EventName == StoryEventGateFailed || EventName == StoryEventAlarmRaised
		|| EventName == StoryEventPrologueEnd;
}

bool UKochStoryFlowSubsystem::IsPrologueWorld(const UWorld& World)
{
	return UWorld::RemovePIEPrefix(World.GetOutermost()->GetName()) == GetDefault<UKochUISettings>()->PrologueMap.GetLongPackageName();
}

void UKochStoryFlowSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	bActive = IsPrologueWorld(InWorld);
	if (!bActive)
	{
		return;
	}

	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(&InWorld))
	{
		Narrative->OnStoryEvent.AddUniqueDynamic(this, &UKochStoryFlowSubsystem::HandleStoryEvent);
	}
	Dialogue = NewObject<UKochInkDialogue>(this);
	Dialogue->Start(&InWorld);
	// Continue / a chapter resumes mid-run: no intro card or opening scene
	const UKochSaveSubsystem* Saves = UKochSaveSubsystem::Get(&InWorld);
	bIntroPending = !(Saves && Saves->IsRestoring());
}

void UKochStoryFlowSubsystem::Deinitialize()
{
	if (Dialogue)
	{
		Dialogue->Shutdown();
		Dialogue = nullptr;
	}
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(GetWorld()))
	{
		Narrative->OnStoryEvent.RemoveDynamic(this, &UKochStoryFlowSubsystem::HandleStoryEvent);
	}
	Super::Deinitialize();
}

bool UKochStoryFlowSubsystem::ConsumeIntro()
{
	const bool bShow = bActive && bIntroPending && CVarKochSkipIntro.GetValueOnGameThread() == 0;
	bIntroPending = false;
	return bShow;
}

void UKochStoryFlowSubsystem::IntroFinished()
{
	if (!bActive || bIntroDone)
	{
		return;
	}
	bIntroDone = true;
	bIntroPending = false;
	// a restored run already had its Prologue.Start (in the save's events); firing it again would replay its line
	if (const UKochSaveSubsystem* Saves = UKochSaveSubsystem::Get(GetWorld()); Saves && Saves->IsRestoring())
	{
		return;
	}
	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(GetWorld()))
	{
		Narrative->NotifyStoryEvent(StoryEventPrologueStart);
	}
}

void UKochStoryFlowSubsystem::GetCardText(EKochStoryCard Card, FText& OutTitle, FText& OutBody)
{
	// Card text is placeholder until the writer delivers it (docs/lore/open_questions.md); the body only restates canon
	switch (Card)
	{
	case EKochStoryCard::Intro:
		OutTitle = LOCTEXT("IntroTitle", "PROLOGUE");
		OutBody = LOCTEXT("IntroBody",
			"Three weeks ago KOCH fired you and erased you: badge dead, pay stopped, name gone from every screen.\n\n"
			"You carry a guitar case with a gun hidden inside. Across the road stands the headquarters of KOCH. "
			"You are here to take the company and its people down, and it starts at the gate.");
		break;
	case EKochStoryCard::PrologueEnd:
		OutTitle = LOCTEXT("EndTitle", "PROLOGUE COMPLETE");
		OutBody = LOCTEXT("EndBody", "The gate, the yard and the garden are behind you. KOCH knows your face now, and the lockdown has only started. Somewhere above, the people who signed your papers are watching the cameras.\n\nThe story continues.");
		break;
	}
}

void UKochStoryFlowSubsystem::HandleStoryEvent(FName EventName)
{
	UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(GetWorld());
	if (!Narrative)
	{
		return;
	}

	// Objective lines are navigation, not lore: they only name canon places and beats (gate, guard, Block C)
	if (EventName == StoryEventPrologueStart)
	{
		Narrative->SetObjective(LOCTEXT("ObjGate", "Cross the road to the KOCH gate."));
	}
	else if (EventName == StoryEventGateRefused)
	{
		Narrative->SetObjective(LOCTEXT("ObjGuard", "The turnstile won't let you in. Deal with the guard."));
	}
	else if (EventName == StoryEventGateWon)
	{
		Narrative->SetObjective(LOCTEXT("ObjBlockC", "You're through. Head across the campus to Block C."));
	}
	else if (EventName == StoryEventGateFailed)
	{
		Narrative->SetObjective(LOCTEXT("ObjRetry", "Get past the KOCH checkpoint."));
	}
	else if (EventName == StoryEventAlarmRaised)
	{
		Narrative->SetObjective(LOCTEXT("ObjAlarm", "KOCH security is on to you. Fight your way to Block C."));
	}
	else if (EventName == StoryEventPrologueEnd)
	{
		Narrative->SetObjective(FText::GetEmpty());
		if (Dialogue)
		{
			Dialogue->Stop();
		}
		// an outro cutscene on the same event plays first; the card follows when it ends (or is skipped)
		UKochCinematicSubsystem* Cinematics = UKochCinematicSubsystem::Get(this);
		if (Cinematics && (Cinematics->GetActiveTrigger() == StoryEventPrologueEnd || Cinematics->WouldPlayFor(StoryEventPrologueEnd)))
		{
			Cinematics->OnStateChanged.Remove(OutroHandle);
			OutroHandle = Cinematics->OnStateChanged.AddWeakLambda(this, [this](bool bPlaying, FName Trigger)
			{
				if (!bPlaying && Trigger == StoryEventPrologueEnd)
				{
					if (UKochCinematicSubsystem* Done = UKochCinematicSubsystem::Get(this))
					{
						Done->OnStateChanged.Remove(OutroHandle);
					}
					OutroHandle.Reset();
					OnCardRequested.Broadcast(EKochStoryCard::PrologueEnd);
				}
			});
			return;
		}
		OnCardRequested.Broadcast(EKochStoryCard::PrologueEnd);
		return;
	}

	if (Dialogue)
	{
		Dialogue->PlayForEvent(EventName);
	}
}

#undef LOCTEXT_NAMESPACE
