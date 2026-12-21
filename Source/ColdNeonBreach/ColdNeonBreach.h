// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Main log category used across the project (general, cheats, HUD message echo) */
DECLARE_LOG_CATEGORY_EXTERN(LogColdNeonBreach, Log, All);

/** Per-system categories (Tier 1 #5). Filter them in the Output Log, or raise verbosity at
 *  runtime with the console command:  Log LogCNAI Verbose  */
DECLARE_LOG_CATEGORY_EXTERN(LogCNAI, Log, All);       // StateAIController: perception, alerts, attacks
DECLARE_LOG_CATEGORY_EXTERN(LogCNCombat, Log, All);   // HealthComponent, weapon fire/reload, EMP stun
DECLARE_LOG_CATEGORY_EXTERN(LogCNHacking, Log, All);  // Terminals, blast doors, hack minigame
DECLARE_LOG_CATEGORY_EXTERN(LogCNGadgets, Log, All);  // EMP decoy and pickups
DECLARE_LOG_CATEGORY_EXTERN(LogCNPhysics, Log, All);  // Constrained props (lamp, sign, chained door), impact noise
DECLARE_LOG_CATEGORY_EXTERN(LogCNDialogue, Log, All); // Kaelen / Whisper dynamic dialogue (UCNDialogueSubsystem)
DECLARE_LOG_CATEGORY_EXTERN(LogCNGame, Log, All);     // Checkpoints, fail states, respawn
DECLARE_LOG_CATEGORY_EXTERN(LogCNLogs, Log, All);     // Found / encrypted logs, Redaction (UCNLogSubsystem)

/** Custom trace channel for hitscan weapons (Project Settings > Collision > "Weapon").
 *  Default response is Block; Pawn/CharacterCapsule/Ragdoll ignore it, so traces reach the
 *  CharacterMesh physics asset and return a real BoneName for regional damage. */
#define ECC_Weapon ECC_GameTraceChannel4