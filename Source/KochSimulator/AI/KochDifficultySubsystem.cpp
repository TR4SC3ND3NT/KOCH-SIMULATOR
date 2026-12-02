// See KochDifficultySubsystem.h.

#include "KochDifficultySubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "KochSimulator.h"

namespace
{
	TOptional<EKochDifficulty> ConsoleDifficulty; // kept for the process, so it survives Play restarts in the editor

	FAutoConsoleCommandWithWorldAndArgs DifficultyCommand(
		TEXT("koch.Difficulty"),
		TEXT("Enemy difficulty: easy, medium or hard."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const UEnum* Enum = StaticEnum<EKochDifficulty>();
			const int64 Value = Args.Num() == 1 ? Enum->GetValueByNameString(Args[0]) : INDEX_NONE;
			if (Value == INDEX_NONE || Value > static_cast<int64>(EKochDifficulty::Hard))
			{
				UE_LOG(LogKochSimulator, Display, TEXT("Usage: koch.Difficulty easy|medium|hard"));
				return;
			}
			ConsoleDifficulty = static_cast<EKochDifficulty>(Value);
			if (UKochDifficultySubsystem* Subsystem = UKochDifficultySubsystem::Get(World))
			{
				Subsystem->SetDifficulty(*ConsoleDifficulty);
			}
			UE_LOG(LogKochSimulator, Display, TEXT("Enemy difficulty: %s"), *Args[0]);
		}));
}

void UKochDifficultySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Difficulty = ConsoleDifficulty.IsSet() ? *ConsoleDifficulty : DefaultDifficulty;
}

void UKochDifficultySubsystem::SetDifficulty(EKochDifficulty NewDifficulty)
{
	if (NewDifficulty == Difficulty)
	{
		return;
	}
	Difficulty = NewDifficulty;
	OnDifficultyChanged.Broadcast(Difficulty);
}

UKochDifficultySubsystem* UKochDifficultySubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UKochDifficultySubsystem>() : nullptr;
}

EKochDifficulty UKochDifficultySubsystem::GetCurrent(const UObject* WorldContext)
{
	const UKochDifficultySubsystem* Subsystem = Get(WorldContext);
	return Subsystem ? Subsystem->GetDifficulty() : EKochDifficulty::Medium;
}
