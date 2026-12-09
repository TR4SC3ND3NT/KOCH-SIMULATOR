// See KochPlaytestLog.h.

#include "Narrative/KochPlaytestLog.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "Narrative/KochStoryFlowSubsystem.h"
#include "Combat/KochKillFeedSubsystem.h"
#include "UI/KochUISettings.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/DateTime.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "KochSimulator.h"

namespace
{
	TAutoConsoleVariable<int32> CVarKochPlaytestLog(
		TEXT("koch.PlaytestLog"), UE_BUILD_SHIPPING ? 0 : 1,
		TEXT("1: write one CSV per play session to Saved/Playtest/ (story beats, deaths, idle spots). Read when a map starts."),
		ECVF_Default);

	constexpr float PlaytestIdleCheck = 1.0f;     // s between idle checks
	constexpr double PlaytestIdleSeconds = 20.0;  // s standing still before a row is written
	constexpr double PlaytestIdleRadius = 75.0;   // cm the player may drift and still count as standing still
	const FName PlaytestPlayerDied(TEXT("Player.Died"));

	FString PlaytestCsv(const FString& Field)
	{
		if (Field.Contains(TEXT(",")) || Field.Contains(TEXT("\"")) || Field.Contains(TEXT("\n")))
		{
			return TEXT("\"") + Field.Replace(TEXT("\""), TEXT("\"\"")).Replace(TEXT("\n"), TEXT(" ")) + TEXT("\"");
		}
		return Field;
	}

	FString PlaytestAlertName(EKochAlertLevel Level)
	{
		switch (Level)
		{
		case EKochAlertLevel::Suspicious: return TEXT("Suspicious");
		case EKochAlertLevel::Alarm: return TEXT("Alarm");
		case EKochAlertLevel::Search: return TEXT("Search");
		default: return TEXT("Calm");
		}
	}
}

UKochPlaytestLog* UKochPlaytestLog::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UKochPlaytestLog>() : nullptr;
}

bool UKochPlaytestLog::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochPlaytestLog::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (CVarKochPlaytestLog.GetValueOnGameThread() == 0)
	{
		return;
	}
	// the main menu is not a play session
	const FString MapPackage = UWorld::RemovePIEPrefix(InWorld.GetOutermost()->GetName());
	if (MapPackage == GetDefault<UKochUISettings>()->MainMenuMap.GetLongPackageName())
	{
		return;
	}

	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Playtest");
	IFileManager::Get().MakeDirectory(*Dir, true);
	const FString Path = Dir / FString::Printf(TEXT("Playtest_%s.csv"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H-%M-%S")));
	File.Reset(IFileManager::Get().CreateFileWriter(*Path, FILEWRITE_AllowRead));
	if (!File)
	{
		UE_LOG(LogKochSimulator, Warning, TEXT("Playtest log: cannot write %s"), *Path);
		return;
	}
	UE_LOG(LogKochSimulator, Log, TEXT("Playtest log: %s"), *FPaths::ConvertRelativePathToFull(Path));

	const FTCHARToUTF8 Header(TEXT("session_s,event,detail,beat,beat_s,x,y,z,alert,objective\n"));
	File->Serialize(const_cast<ANSICHAR*>(Header.Get()), Header.Length());

	SessionStart = FPlatformTime::Seconds();
	BeatStart = SessionStart;
	CurrentBeat = TEXT("Session.Start");
	AlertName = TEXT("Calm");

	if (UKochNarrativeSubsystem* Narrative = UKochNarrativeSubsystem::Get(&InWorld))
	{
		Narrative->OnStoryEvent.AddUniqueDynamic(this, &UKochPlaytestLog::HandleStoryEvent);
		Narrative->OnObjectiveChanged.AddUniqueDynamic(this, &UKochPlaytestLog::HandleObjective);
	}
	if (UKochAlertSubsystem* Alert = UKochAlertSubsystem::Get(&InWorld))
	{
		Alert->OnAlertChanged.AddUniqueDynamic(this, &UKochPlaytestLog::HandleAlert);
		AlertName = PlaytestAlertName(Alert->GetAlertLevel());
	}
	if (UKochKillFeedSubsystem* KillFeed = InWorld.GetSubsystem<UKochKillFeedSubsystem>())
	{
		KillFeed->OnKill.AddUniqueDynamic(this, &UKochPlaytestLog::HandleKill);
	}
	InWorld.GetTimerManager().SetTimer(IdleTimer, this, &UKochPlaytestLog::CheckIdle, PlaytestIdleCheck, true);

	WriteRow(TEXT("Session.Start"), FString::Printf(TEXT("map=%s build=%s %s"), *FPaths::GetBaseFilename(MapPackage),
		LexToString(FApp::GetBuildConfiguration()), InWorld.WorldType == EWorldType::PIE ? TEXT("PIE") : TEXT("Game")), nullptr, -1.0);
}

void UKochPlaytestLog::Deinitialize()
{
	if (File)
	{
		const double Now = FPlatformTime::Seconds();
		if (bIdleLogged)
		{
			WriteRow(TEXT("Idle.End"), TEXT("session ended while idle"), &IdleAnchor, -1.0);
		}
		BeatTimes.Add({ CurrentBeat, Now - BeatStart });
		WriteRow(TEXT("Session.End"), FString(), nullptr, Now - BeatStart);
		for (const TPair<FName, double>& Beat : BeatTimes)
		{
			WriteRow(TEXT("Beat.Time"), Beat.Key.ToString(), nullptr, Beat.Value);
		}
		File->Close();
		File.Reset();
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(IdleTimer);
	}
	Super::Deinitialize();
}

double UKochPlaytestLog::SessionSeconds() const
{
	return FPlatformTime::Seconds() - SessionStart;
}

bool UKochPlaytestLog::GetPlayerLocation(FVector& OutLocation) const
{
	const UWorld* World = GetWorld();
	const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (!Pawn)
	{
		return false;
	}
	OutLocation = Pawn->GetActorLocation();
	return true;
}

void UKochPlaytestLog::LogEvent(const FString& Event, const FString& Detail, const FVector* Location)
{
	if (File)
	{
		WriteRow(Event, Detail, Location, -1.0);
	}
}

void UKochPlaytestLog::WriteRow(const FString& Event, const FString& Detail, const FVector* Location, double BeatSeconds)
{
	if (!File)
	{
		return;
	}
	FVector Where = Location ? *Location : FVector::ZeroVector;
	const bool bWhere = Location || GetPlayerLocation(Where);
	const FString Line = FString::Printf(TEXT("%.1f,%s,%s,%s,%s,%s,%s,%s,%s,%s\n"),
		SessionSeconds(), *PlaytestCsv(Event), *PlaytestCsv(Detail), *PlaytestCsv(CurrentBeat.ToString()),
		BeatSeconds >= 0.0 ? *FString::Printf(TEXT("%.1f"), BeatSeconds) : TEXT(""),
		bWhere ? *FString::Printf(TEXT("%.0f"), Where.X) : TEXT(""),
		bWhere ? *FString::Printf(TEXT("%.0f"), Where.Y) : TEXT(""),
		bWhere ? *FString::Printf(TEXT("%.0f"), Where.Z) : TEXT(""),
		*AlertName, *PlaytestCsv(Objective));
	const FTCHARToUTF8 Utf8(*Line);
	File->Serialize(const_cast<ANSICHAR*>(Utf8.Get()), Utf8.Length());
	File->Flush(); // a crash or a killed process still leaves every row on disk
}

void UKochPlaytestLog::HandleStoryEvent(FName EventName)
{
	if (EventName == PlaytestPlayerDied)
	{
		// the controller and the checkpoint subsystem may both report one death
		const double Now = FPlatformTime::Seconds();
		if (Now - LastDeathRow < 2.0)
		{
			return;
		}
		LastDeathRow = Now;
		WriteRow(TEXT("Death"), LastDeathCause.IsEmpty() ? TEXT("unknown cause") : LastDeathCause, nullptr, -1.0);
		LastDeathCause.Reset();
		return;
	}
	if (!UKochStoryFlowSubsystem::IsBeat(EventName))
	{
		WriteRow(EventName.ToString(), TEXT("story event"), nullptr, -1.0);
		return;
	}
	// the row carries the time it took to get here from the previous beat
	const double Now = FPlatformTime::Seconds();
	const double Spent = Now - BeatStart;
	BeatTimes.Add({ CurrentBeat, Spent });
	CurrentBeat = EventName;
	BeatStart = Now;
	WriteRow(EventName.ToString(), TEXT("story beat"), nullptr, Spent);
}

void UKochPlaytestLog::HandleObjective(const FText& InObjective)
{
	Objective = InObjective.ToString();
	WriteRow(TEXT("Objective"), Objective, nullptr, -1.0);
}

void UKochPlaytestLog::HandleAlert(EKochAlertLevel NewLevel, EKochAlertLevel OldLevel)
{
	AlertName = PlaytestAlertName(NewLevel);
	WriteRow(TEXT("Alert"), PlaytestAlertName(OldLevel) + TEXT(" -> ") + AlertName, nullptr, -1.0);
}

void UKochPlaytestLog::HandleKill(const FKochKillInfo& Kill)
{
	if (!Kill.bVictimIsPlayer)
	{
		return;
	}
	FString Weapon = Kill.WeaponIcon ? Kill.WeaponIcon->GetName() : FString();
	Weapon.RemoveFromStart(TEXT("T_KillIcon_"));
	LastDeathCause = FString::Printf(TEXT("killed by %s%s%s"), Kill.KillerName.IsEmpty() ? TEXT("unknown") : *Kill.KillerName.ToString(),
		Weapon.IsEmpty() ? TEXT("") : *(TEXT(" (") + Weapon + TEXT(")")), Kill.bHeadshot ? TEXT(", headshot") : TEXT(""));
}

void UKochPlaytestLog::CheckIdle()
{
	const UWorld* World = GetWorld();
	FVector Location;
	if (!World || !GetPlayerLocation(Location))
	{
		bHasAnchor = false;
		return;
	}
	const double Now = World->GetTimeSeconds(); // game time: pauses and cards do not count as standing still
	if (!bHasAnchor || FVector::DistSquared(Location, IdleAnchor) > FMath::Square(PlaytestIdleRadius))
	{
		if (bIdleLogged)
		{
			WriteRow(TEXT("Idle.End"), FString::Printf(TEXT("stood still %.0f s"), Now - IdleSince), &IdleAnchor, -1.0);
		}
		IdleAnchor = Location;
		IdleSince = Now;
		bHasAnchor = true;
		bIdleLogged = false;
		return;
	}
	if (!bIdleLogged && Now - IdleSince >= PlaytestIdleSeconds)
	{
		bIdleLogged = true;
		WriteRow(TEXT("Idle"), FString::Printf(TEXT("standing still %.0f s+"), PlaytestIdleSeconds), &IdleAnchor, -1.0);
	}
}
