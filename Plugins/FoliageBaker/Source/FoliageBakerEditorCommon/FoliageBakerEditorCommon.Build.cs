using UnrealBuildTool;

public class FoliageBakerEditorCommon : ModuleRules
{
	public FoliageBakerEditorCommon(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"FoliageBakerCore",
				"Slate",
				"SlateCore",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetRegistry",
				"Engine",
				"InputCore",
				"MessageLog",
				"Slate",
				"SlateCore",
				"StaticMeshEditor",
				"UnrealEd",
				"PropertyEditor",
			}
		);
	}
}
