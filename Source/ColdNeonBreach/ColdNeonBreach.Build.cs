// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class ColdNeonBreach : ModuleRules
{
	public ColdNeonBreach(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"UMG",
			"Slate",
            "AIModule",
			"NavigationSystem",
			// Behavior Tree nodes (UBTTask_CNFollowPatrolRoute)
			"GameplayTasks",
            "UMG",
			"Slate",
			"SlateCore",
			// Phone companion web server for the hacking minigame (UCNCompanionSubsystem)
			"HTTPServer",
			"Json",
			"Sockets",
			// Dialogue triggers (UCNDialogueSubsystem, DT_Dialogue)
			"GameplayTags",
			// Phone camera feed JPEG encode (ACNCameraFeed, Whisper Ops step 6)
			"ImageWrapper"
        });

		PrivateDependencyModuleNames.AddRange(new string[] { });

		// Gameplay Debugger category "Whisper" (Whisper Ops step 7). Adds the GameplayDebugger module only
		// where the target uses it (not Shipping); code is guarded with WITH_GAMEPLAY_DEBUGGER.
		SetupGameplayDebuggerSupport(Target);

		PublicIncludePaths.AddRange(new string[] {
			"ColdNeonBreach"
		});

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
