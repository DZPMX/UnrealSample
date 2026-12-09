#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerProxyBakeSettings.h"

#include "FoliageBakerImpostorSettings.generated.h"

UENUM()
enum class EFoliageBakerImpostorCoverage : uint8
{
	UpperHemisphere UMETA(DisplayName = "Upper Hemisphere"),
	FullSphere UMETA(DisplayName = "Full Sphere")
};

UCLASS(config = EditorPerProjectUserSettings, Transient, PrioritizeCategories = ("Mesh", "Feature", "Asset", "Material"), meta = (DisplayName = "Foliage Baker - Impostor"))
class FOLIAGEBAKERIMPOSTOR_API UFoliageBakerImpostorSettings final : public UFoliageBakerProxyBakeSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(config, EditAnywhere, Category = "Feature|Sampling")
	EFoliageBakerImpostorCoverage Coverage = EFoliageBakerImpostorCoverage::UpperHemisphere;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Sampling", meta = (ClampMin = "3", ClampMax = "8", DisplayName = "Frame Grid Size", ToolTip = "Number of rows and columns in the octahedral direction grid. The baker captures Frame Grid Size squared views."))
	int32 FrameGridSize = 4;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Classification", meta = (DisplayName = "Trunk Material Keywords", ToolTip = "Material or parent material names containing any keyword are classified as trunk. All other materials are classified as leaf."))
	TArray<FString> TrunkMaterialKeywords = { TEXT("Trunk") };

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture|Outputs", meta = (DisplayName = "Bake PRTShadowTex", ToolTip = "Bakes twelve upper-hemisphere light directions in source local space. The generated material instance samples PRTShadowTex using the same frame UVs and weights as Base Color."))
	bool bBakePRTShadowTex = false;

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Asset", meta = (DisplayName = "PRTShadowTex Texture Suffix", ToolTip = "Suffix added after the source Static Mesh name for the generated PRTShadowTex atlas texture, for example T_Tree_Billboard_PRTShadowTex."))
	FString PRTShadowTextureSuffix = TEXT("_Billboard_PRTShadowTex");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Material", meta = (DisplayName = "Frames XY Parameter", ToolTip = "Scalar parameter receiving the shared row and column count used by the square octahedral atlas."))
	FName FramesParameterName = TEXT("FramesXY");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Material", meta = (DisplayName = "Default Mesh Size Parameter", ToolTip = "Scalar parameter receiving the shared square capture and proxy diameter."))
	FName DefaultMeshSizeParameterName = TEXT("Default Mesh Size");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Material", meta = (DisplayName = "Pivot Offset Parameter", ToolTip = "Vector parameter receiving the selected-LOD local bounds center relative to the source asset pivot."))
	FName PivotOffsetParameterName = TEXT("Pivot Offset");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Material", meta = (DisplayName = "Upper Hemisphere Switch Parameter", ToolTip = "Static switch enabled for Upper Hemisphere capture and disabled for Full Sphere capture."))
	FName UpperHemisphereStaticSwitchParameterName = TEXT("UpperHemisphereOnlyImpostor");
};
