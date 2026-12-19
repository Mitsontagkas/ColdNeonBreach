// Copyright Epic Games, Inc. All Rights Reserved.

#include "ColdNeonBreachGameMode.h"
#include "CNCheckpointSubsystem.h"

AColdNeonBreachGameMode::AColdNeonBreachGameMode()
{
	// stub
}

void AColdNeonBreachGameMode::RestartPlayer(AController* NewPlayer)
{
	if (UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this))
	{
		if (Checkpoints->TryRestartPlayerAtCheckpoint(this, NewPlayer))
		{
			return;
		}
	}

	Super::RestartPlayer(NewPlayer);
}
