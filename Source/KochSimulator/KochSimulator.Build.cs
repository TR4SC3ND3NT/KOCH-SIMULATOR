// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class KochSimulator : ModuleRules
{
	public KochSimulator(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"Json",
			"EnhancedInput",
			"AIModule",
			"NavigationSystem",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"UMG",
			"Slate",
			"SlateCore",
			"PhysicsCore",
			"Niagara",
			"EngineCameras",
			"GameplayTags"
		});

		PrivateDependencyModuleNames.AddRange(new string[] { });

		PublicIncludePaths.AddRange(new string[] {
			"KochSimulator",
			"KochSimulator/AI",
			"KochSimulator/Combat",
			"KochSimulator/UI",
			"KochSimulator/Variant_Horror",
			"KochSimulator/Variant_Horror/UI",
			"KochSimulator/Variant_Shooter",
			"KochSimulator/Variant_Shooter/AI",
			"KochSimulator/Variant_Shooter/UI",
			"KochSimulator/Variant_Shooter/Weapons"
		});

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
