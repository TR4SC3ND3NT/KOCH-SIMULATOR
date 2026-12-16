// Copyright Epic Games, Inc. All Rights Reserved.

using System.IO;
using EpicGames.Core;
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
			"AnimationCore",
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
			"AudioMixer",
			"GameplayTags"
		});

		// DeveloperSettings: UKochUISettings (menu/game maps, story and audio assets)
		// LevelSequence/MovieScene: the opening scene; MoviePlayer: the loading screen between maps
		PrivateDependencyModuleNames.AddRange(new string[] { "DeveloperSettings", "LevelSequence", "MovieScene", "MoviePlayer" });

		// ImageWrapper/ImageCore: save-game thumbnails (JPEG in the save, decoded for the menu and the loading screen);
		// AssetRegistry: cinematics found by class under /Game/KochSimulator/Narrative
		PrivateDependencyModuleNames.AddRange(new string[] { "ImageWrapper", "ImageCore", "AssetRegistry", "RenderCore", "ApplicationCore" });

		// Ink dialogue (Narrative, R4) uses the Inkpot plugin only where the .uproject enables it and its source is checked
		// out (git submodule); otherwise KOCH_WITH_INKPOT=0 and the dialogue falls back to plain subtitle lines.
		bool bWithInkpot = IsProjectPluginEnabled(Target, "Inkpot");
		if (bWithInkpot)
		{
			PrivateDependencyModuleNames.Add("Inkpot");
		}
		PublicDefinitions.Add("KOCH_WITH_INKPOT=" + (bWithInkpot ? "1" : "0"));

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
	}

	/** True if the .uproject enables the plugin and its descriptor exists under the project's Plugins folder. */
	private static bool IsProjectPluginEnabled(ReadOnlyTargetRules Target, string PluginName)
	{
		if (Target.ProjectFile == null)
		{
			return false;
		}
		string ProjectDir = Target.ProjectFile.Directory.FullName;
		if (!File.Exists(Path.Combine(ProjectDir, "Plugins", PluginName, PluginName + ".uplugin")))
		{
			return false;
		}
		JsonObject Project = JsonObject.Read(Target.ProjectFile);
		JsonObject[] Plugins;
		if (!Project.TryGetObjectArrayField("Plugins", out Plugins))
		{
			return false;
		}
		foreach (JsonObject Plugin in Plugins)
		{
			string Name;
			bool bEnabled;
			if (Plugin.TryGetStringField("Name", out Name) && Name == PluginName && Plugin.TryGetBoolField("Enabled", out bEnabled))
			{
				return bEnabled;
			}
		}
		return false;
	}
}
