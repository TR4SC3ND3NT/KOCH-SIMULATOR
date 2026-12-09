// Copyright Epic Games, Inc. All Rights Reserved.

#include "KochSimulatorGameMode.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "World/KochCheckpointSubsystem.h"

AKochSimulatorGameMode::AKochSimulatorGameMode()
{
	// stub
}

AActor* AKochSimulatorGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	if (AActor* Checkpoint = UKochCheckpointSubsystem::FindRespawnPoint(this)) { return Checkpoint; } // R3: respawn at the last checkpoint
	if (!PreferredStartTag.IsNone())
	{
		for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
		{
			if (It->PlayerStartTag == PreferredStartTag)
			{
				return *It;
			}
		}
	}

	return Super::ChoosePlayerStart_Implementation(Player);
}
