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
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AnimGraphRuntime",
				"EngineCameras",
				"EnhancedInput",
				"LocalWind",
			}
		);
	}
}
