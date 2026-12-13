using UnrealBuildTool;

public class Character3C : ModuleRules
{
	public Character3C(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				// AnimNotifyState_SkillWind.h exposes the LocalWind motor settings.
				"LocalWind",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AnimGraphRuntime",
				"EngineCameras",
				"EnhancedInput",
				// AnimNotifyState_LeafForceField sets the leaf Niagara system's force field parameters.
				"Niagara",
			}
		);
	}
}
