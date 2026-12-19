// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "ColdNeonBreachGameMode.generated.h"

/**
 *  Simple GameMode for a third person game
 */
UCLASS(abstract)
class AColdNeonBreachGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	
	/** Constructor */
	AColdNeonBreachGameMode();

	/** Spawns the player at the last checkpoint (UCNCheckpointSubsystem) when there is one, else at a PlayerStart. */
	virtual void RestartPlayer(AController* NewPlayer) override;
};



