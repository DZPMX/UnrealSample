using UnrealBuildTool;

public class FoliageBakerCards : ModuleRules
{
	public FoliageBakerCards(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"FoliageBakerCore",
				"FoliageBakerEditorCommon",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Engine",
				"MaterialBaking",
				"MeshDescription",
				"MeshReductionInterface",
				"MeshUtilitiesCommon",
				"StaticMeshDescription",
			}
		);
	}
}
