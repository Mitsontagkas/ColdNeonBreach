// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

#if WITH_GAMEPLAY_DEBUGGER

#include "GameplayDebuggerCategory.h"

class APlayerController;
class AActor;

/**
 * Gameplay Debugger category "Whisper" (Whisper Ops step 7). Apostrophe key, then this category's number.
 *
 * Text: link state, Trace, phone (last request), solo mode / AI Whisper, cooldowns, last AI action,
 * live camera feed, pending encrypted logs.
 * World: every security camera's view cone coloured by state (green sweep, yellow suspicious, red alert,
 * cyan looped, grey off), pinged enemies, and a line to the last AI Whisper target.
 * Registered by the game module (ColdNeonBreach.cpp). Not compiled in Shipping.
 */
class FCNGameplayDebuggerCategory_Whisper : public FGameplayDebuggerCategory
{
public:
	FCNGameplayDebuggerCategory_Whisper();

	virtual void CollectData(APlayerController* OwnerPC, AActor* DebugActor) override;

	static TSharedRef<FGameplayDebuggerCategory> MakeInstance();
};

#endif // WITH_GAMEPLAY_DEBUGGER
