#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerProxyBakeSettings.h"

#include "FoliageBakerCardsSettings.generated.h"

class UMaterialInstanceConstant;

UENUM()
enum class EFoliageBakerCardMode : uint8
{
	Billboard UMETA(DisplayName = "Billboard"),
	CrossCards UMETA(DisplayName = "Cross Cards"),
	MultiBillboard UMETA(DisplayName = "MultiBillboard")
};

UENUM()
enum class EFoliageBakerSingleCaptureAxis : uint8
{
	PositiveX UMETA(DisplayName = "+X"),
	NegativeX UMETA(DisplayName = "-X"),
	PositiveY UMETA(DisplayName = "+Y"),
	NegativeY UMETA(DisplayName = "-Y")
};

UENUM()
enum class EFoliageBakerBillboardMode : uint8
{
	SinglePlane = 0 UMETA(DisplayName = "Single Plane - One View"),
	SinglePlaneTwoViews = 2 UMETA(DisplayName = "Single Plane - Two Views")
};

UCLASS(Abstract, config = EditorPerProjectUserSettings, Transient, PrioritizeCategories = ("Mesh", "Feature", "Asset", "Material"))
class FOLIAGEBAKERCARDS_API UFoliageBakerCardsSettings : public UFoliageBakerProxyBakeSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(config)
	EFoliageBakerCardMode Mode = EFoliageBakerCardMode::Billboard;

	UPROPERTY(config, EditAnywhere, Category = "Feature", meta = (DisplayName = "Billboard Mode", EditCondition = "Mode == EFoliageBakerCardMode::Billboard", EditConditionHides, ToolTip = "One View captures a single view on one camera-facing plane. Two Views adds a second capture rotated 90 degrees around local +Z and stores both tiles on one plane, in UV0 and UV1."))
	EFoliageBakerBillboardMode BillboardMode = EFoliageBakerBillboardMode::SinglePlane;

	UPROPERTY(config, EditAnywhere, Category = "Feature", meta = (DisplayName = "Capture Axis", EditCondition = "Mode == EFoliageBakerCardMode::Billboard || Mode == EFoliageBakerCardMode::MultiBillboard", EditConditionHides, ToolTip = "Local axis the camera sits on, looking at the source. Two Views rotates it 90 degrees around local +Z for its second capture; MultiBillboard uses it as the normal of every Billboard stack."))
	EFoliageBakerSingleCaptureAxis SingleCaptureAxis = EFoliageBakerSingleCaptureAxis::PositiveX;

	UPROPERTY(config, EditAnywhere, Category = "Feature", meta = (ClampMin = "2", ClampMax = "5", EditCondition = "Mode == EFoliageBakerCardMode::CrossCards", EditConditionHides, ToolTip = "Number of vertical planes spread evenly over 180 degrees. Each plane is baked from both sides, and all planes cross on the vertical axis through the mesh's local origin."))
	int32 CrossCardPlaneCount = 2;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Trunk Leaf Mask", meta = (DisplayName = "Trunk Material Keywords", EditCondition = "Mode != EFoliageBakerCardMode::MultiBillboard", EditConditionHides, ToolTip = "Source materials whose instance or parent name contains a keyword are trunk; all other visible triangles are leaf. Empty means everything is leaf."))
	TArray<FString> TrunkMaterialKeywords = { TEXT("Trunk") };

	UPROPERTY(config, EditAnywhere, Category = "Feature|Leaf Selection", meta = (DisplayName = "Leaf Material Keywords", EditCondition = "Mode == EFoliageBakerCardMode::MultiBillboard", EditConditionHides, ToolTip = "Source materials whose instance or parent name contains a keyword are baked as leaves. The rest is left out; Include Reduced Trunk can keep it as mesh. Needs at least one keyword."))
	TArray<FString> LeafMaterialKeywords = { TEXT("Leaf") };

	UPROPERTY(config, EditAnywhere, Category = "Feature|Clustering", meta = (ClampMin = "1", ClampMax = "128", DisplayName = "Cluster Count", EditCondition = "Mode == EFoliageBakerCardMode::MultiBillboard", EditConditionHides, ToolTip = "Maximum number of spatial leaf clusters. Connected leaf components are clustered in source-local 3D space; the actual count cannot exceed the number of connected components."))
	int32 MultiBillboardClusterCount = 16;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Clustering", meta = (ClampMin = "2", ClampMax = "8", DisplayName = "Billboards Per Cluster", EditCondition = "Mode == EFoliageBakerCardMode::MultiBillboard", EditConditionHides, ToolTip = "Maximum number of parallel depth layers generated inside each spatial leaf cluster. Connected leaf components are assigned to layers by their center depth along Capture Axis. Empty layers are omitted."))
	int32 MultiBillboardsPerCluster = 3;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Trunk", meta = (DisplayName = "Include Reduced Trunk", EditCondition = "Mode == EFoliageBakerCardMode::MultiBillboard", EditConditionHides, ToolTip = "Keeps all non-leaf source geometry, simplifies it with Unreal Engine's standard Static Mesh reducer, preserves its source materials and UVs, and merges it with the generated leaf Billboards."))
	bool bIncludeReducedTrunk = true;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Trunk", meta = (ClampMin = "0.05", ClampMax = "1.0", UIMin = "0.05", UIMax = "1.0", DisplayName = "Trunk Triangle Percentage", EditCondition = "Mode == EFoliageBakerCardMode::MultiBillboard && bIncludeReducedTrunk", EditConditionHides, ToolTip = "Fraction of non-leaf source triangles retained by the trunk simplifier. 0.5 targets roughly half of the original trunk and branch triangles."))
	float TrunkTrianglePercentage = 0.5f;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture", meta = (ClampMin = "2", ClampMax = "16", DisplayName = "Alpha Crop Guard", ToolTip = "Extra pixels kept around the detected visible-alpha bounds of each tile. Alpha cropping is always on for Billboard, Cross Cards and MultiBillboard."))
	int32 AlphaCropGuardPixels = 2;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture|Mip", meta = (DisplayName = "Preserve Alpha Mask Values", ToolTip = "Build the coverage-mask mips separately inside every atlas tile, so BaseColor alpha stays exactly 0 or 1. Normal B and A use their own mip filtering."))
	bool bPreserveAlphaMaskValues = true;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture|Mip", meta = (ClampMin = "0.01", ClampMax = "1.0", EditCondition = "bPreserveAlphaMaskValues", EditConditionHides, DisplayName = "Mip Mask Coverage Threshold", ToolTip = "Minimum fraction of covered Mip 0 samples required to keep a destination mip pixel. Lower values preserve fuller foliage silhouettes; higher values remove more thin coverage."))
	float MipMaskCoverageThreshold = 0.35f;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture|Optimization", meta = (DisplayName = "Trim Unused Atlas Space", ToolTip = "On: removes unused outer atlas rows and columns; the result can be non-power-of-two. Off: rounds each dimension up to a power of two and centers the tiles, so sizes such as 512x1024 can result."))
	bool bTrimUnusedAtlasSpace = false;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture|Outputs", meta = (DisplayName = "Bake PRTShadowTex", EditCondition = "Mode != EFoliageBakerCardMode::MultiBillboard", EditConditionHides, ToolTip = "Bakes twelve upper-hemisphere light directions into a linear PRTShadowTex atlas. The generated material instance uses the atlas for directional self-shadowing."))
	bool bBakePRTShadowTex = false;

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Asset", meta = (DisplayName = "PRTShadowTex Texture Suffix", EditCondition = "Mode != EFoliageBakerCardMode::MultiBillboard", EditConditionHides, ToolTip = "Suffix added after the source Static Mesh name for the generated PRTShadowTex atlas texture, for example T_Tree_Billboard_PRTShadowTex."))
	FString PRTShadowTextureSuffix = TEXT("_Billboard_PRTShadowTex");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Material", meta = (DisplayName = "Depth Bounds Center Parameter", ToolTip = "Vector parameter receiving the baked depth bounds center XYZ in source-local centimeters. Used with Depth Bounds Scale and the tile capture direction to restore proxy depth."))
	FName DepthBoundsCenterParameterName = TEXT("DepthBoundsCenter");

};

UCLASS(config = EditorPerProjectUserSettings, Transient, PrioritizeCategories = ("Mesh", "Feature", "Asset", "Material"), meta = (DisplayName = "Foliage Baker - Billboard"))
class FOLIAGEBAKERCARDS_API UFoliageBakerBillboardSettings final : public UFoliageBakerCardsSettings
{
	GENERATED_BODY()

public:
	UFoliageBakerBillboardSettings();

	UPROPERTY(config, EditAnywhere, Category = "Material", meta = (DisplayName = "Single Plane - Two Views Parent Material Instance", EditCondition = "BillboardMode == EFoliageBakerBillboardMode::SinglePlaneTwoViews", EditConditionHides, ToolTip = "Parent for Single Plane - Two Views. The mesh stores the primary tile in UV0, the +90-degree tile in UV1 and the capture direction in UV2.xy; the parent material selects or blends by view angle."))
	TSoftObjectPtr<UMaterialInstanceConstant> SinglePlaneTwoViewsMaterialInstanceTemplate;
};

UCLASS(config = EditorPerProjectUserSettings, Transient, PrioritizeCategories = ("Mesh", "Feature", "Asset", "Material"), meta = (DisplayName = "Foliage Baker - Cross Cards"))
class FOLIAGEBAKERCARDS_API UFoliageBakerCrossCardsSettings final : public UFoliageBakerCardsSettings
{
	GENERATED_BODY()

public:
	UFoliageBakerCrossCardsSettings();
};

UCLASS(config = EditorPerProjectUserSettings, Transient, PrioritizeCategories = ("Mesh", "Feature", "Asset", "Material"), meta = (DisplayName = "Foliage Baker - MultiBillboard"))
class FOLIAGEBAKERCARDS_API UFoliageBakerMultiBillboardSettings final : public UFoliageBakerCardsSettings
{
	GENERATED_BODY()

public:
	UFoliageBakerMultiBillboardSettings();
};
