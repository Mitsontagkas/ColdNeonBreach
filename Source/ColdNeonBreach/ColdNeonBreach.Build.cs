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
            "UMG",
			"Slate",
			"SlateCore"
        });

		PrivateDependencyModuleNames.AddRange(new string[] { });

		PublicIncludePaths.AddRange(new string[] {
			"ColdNeonBreach",
			"ColdNeonBreach/Variant_Platforming",
			"ColdNeonBreach/Variant_Platforming/Animation",
			"ColdNeonBreach/Variant_Combat",
			"ColdNeonBreach/Variant_Combat/AI",
			"ColdNeonBreach/Variant_Combat/Animation",
			"ColdNeonBreach/Variant_Combat/Gameplay",
			"ColdNeonBreach/Variant_Combat/Interfaces",
			"ColdNeonBreach/Variant_Combat/UI",
			"ColdNeonBreach/Variant_SideScrolling",
			"ColdNeonBreach/Variant_SideScrolling/AI",
			"ColdNeonBreach/Variant_SideScrolling/Gameplay",
			"ColdNeonBreach/Variant_SideScrolling/Interfaces",
			"ColdNeonBreach/Variant_SideScrolling/UI"
		});

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
