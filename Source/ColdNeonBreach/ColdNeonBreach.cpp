// Copyright Epic Games, Inc. All Rights Reserved.

#include "ColdNeonBreach.h"
#include "Modules/ModuleManager.h"

#if WITH_GAMEPLAY_DEBUGGER
#include "GameplayDebugger.h"
#include "CNGameplayDebuggerCategory_Whisper.h"
#endif

/** Game module. Registers the project's Gameplay Debugger categories (Whisper Ops step 7). */
class FColdNeonBreachModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
#if WITH_GAMEPLAY_DEBUGGER
		IGameplayDebugger& GameplayDebugger = IGameplayDebugger::Get();
		// Slots 0-4 are the engine's (NavMesh, AI, BehaviorTree, EQS, Perception).
		GameplayDebugger.RegisterCategory(TEXT("Whisper"),
			IGameplayDebugger::FOnGetCategory::CreateStatic(&FCNGameplayDebuggerCategory_Whisper::MakeInstance),
			EGameplayDebuggerCategoryState::EnabledInGame, 5);
		GameplayDebugger.NotifyCategoriesChanged();
#endif
	}

	virtual void ShutdownModule() override
	{
#if WITH_GAMEPLAY_DEBUGGER
		if (IGameplayDebugger::IsAvailable())
		{
			IGameplayDebugger& GameplayDebugger = IGameplayDebugger::Get();
			GameplayDebugger.UnregisterCategory(TEXT("Whisper"));
			GameplayDebugger.NotifyCategoriesChanged();
		}
#endif
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE( FColdNeonBreachModule, ColdNeonBreach, "ColdNeonBreach" );

DEFINE_LOG_CATEGORY(LogColdNeonBreach)
DEFINE_LOG_CATEGORY(LogCNAI)
DEFINE_LOG_CATEGORY(LogCNCombat)
DEFINE_LOG_CATEGORY(LogCNHacking)
DEFINE_LOG_CATEGORY(LogCNGadgets)
DEFINE_LOG_CATEGORY(LogCNPhysics)
DEFINE_LOG_CATEGORY(LogCNDialogue)
DEFINE_LOG_CATEGORY(LogCNGame)
DEFINE_LOG_CATEGORY(LogCNLogs)
