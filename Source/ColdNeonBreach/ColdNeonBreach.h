// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Main log category used across the project */
DECLARE_LOG_CATEGORY_EXTERN(LogColdNeonBreach, Log, All);

/** Custom trace channel for hitscan weapons (Project Settings > Collision > "Weapon").
 *  Default response is Block; Pawn/CharacterCapsule/Ragdoll ignore it, so traces reach the
 *  CharacterMesh physics asset and return a real BoneName for regional damage. */
#define ECC_Weapon ECC_GameTraceChannel4