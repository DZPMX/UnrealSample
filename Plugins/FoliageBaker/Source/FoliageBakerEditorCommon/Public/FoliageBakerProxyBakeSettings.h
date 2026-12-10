#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerMaskedMaterialBaker.h"
#include "FoliageBakerTextureResolution.h"
#include "UObject/Object.h"

#include "FoliageBakerProxyBakeSettings.generated.h"

class UMaterialInstanceConstant;

/**
 * Settings shared by every proxy bake tool (Cards, BillboardClouds and Impostor):
 * source LOD, atlas resolution, texture outputs, asset naming and the parent
 * material contract. Generated asset names are built only from the prefixes
 * and suffixes configured here, so every tool generates the same names by
 * default.
 *
 * PerObjectConfig: each tool panel edits one named settings object, which
 * loads and saves its own config section, so the panel reopens with the
 * values last used. The class default object is never saved to, so it keeps
 * the defaults: the values set in code plus the project's defaults from the
 * class's config section. The panel's Reset restores from it, and the details
 * view compares against it for its per-property reset arrows.
 *
 * ConfigDoNotCheckDefaults: without it SaveConfig does not write a property
 * declared in a base class while its value equals the C++ default, so a
 * project Default ini value for that property would return next session.
 */
UCLASS(Abstract, BlueprintType, config = EditorPerProjectUserSettings, PerObjectConfig, ConfigDoNotCheckDefaults, Transient)
class FOLIAGEBAKEREDITORCOMMON_API UFoliageBakerProxyBakeSettings : public UObject
{
	GENERATED_BODY()

public:
	// Undo and redo change the values without going through the panel, so the
	// restored values are saved here.
	virtual void PostEditUndo() override;

	UPROPERTY(config, EditAnywhere, Category = "Mesh", meta = (ClampMin = "0", ClampMax = "7", DisplayName = "Source LOD Index", ToolTip = "Source Static Mesh LOD used for geometry extraction, projected bounds, material baking, and shared depth encoding. Every queued mesh must contain this LOD."))
	int32 SourceLODIndex = 0;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture", meta = (DisplayName = "Resolution Mode", ToolTip = "Auto chooses the smallest power-of-two atlas that reaches the requested world-space texel density. Manual preserves the configured atlas resolution behavior."))
	EFoliageBakerTextureResolutionMode TextureResolutionMode =
		EFoliageBakerTextureResolutionMode::AutoWorldTexelSize;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture", meta = (ClampMin = "0.01", UIMin = "10.0", UIMax = "1000.0", Suffix = "texels/m", DisplayName = "Target Texels Per Meter", EditCondition = "TextureResolutionMode == EFoliageBakerTextureResolutionMode::AutoWorldTexelSize", EditConditionHides, ToolTip = "Requested atlas texels per source-local meter. Larger values produce higher texture detail and may require a larger atlas. Trunk Card Atlas Scale intentionally modifies this density for trunk cards."))
	double TargetTexelsPerMeter = 20.0;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture", meta = (ClampMin = "64", ClampMax = "4096", DisplayName = "Minimum Atlas Resolution", EditCondition = "TextureResolutionMode == EFoliageBakerTextureResolutionMode::AutoWorldTexelSize", EditConditionHides, ToolTip = "Smallest power-of-two square atlas Auto mode may select. Non-power-of-two values are rounded up."))
	int32 MinimumTextureAtlasResolution = 64;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture", meta = (ClampMin = "64", ClampMax = "4096", DisplayName = "Maximum Atlas Resolution", ToolTip = "Maximum permitted square atlas resolution. Manual mode scales tiles to use this limit; Auto mode stops increasing resolution at this limit."))
	int32 TextureAtlasResolution = 4096;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture|Outputs", meta = (DisplayName = "Bake Base Color / Alpha Mask", ToolTip = "RGB stores BaseColor. A stores the source masked-shader coverage: background 0, visible surface 1."))
	bool bBakeBaseColorAlphaMask = true;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture|Outputs", meta = (DisplayName = "Bake Normal / Mask / Depth", ToolTip = "RG: octahedral normal in object space (Billboard: in each capture's Facing/Right/Up frame). B: trunk 0.5 or leaf 1. A: linear depth, near 1, far 0, uncovered 0.5."))
	bool bBakeNormalMaskDepth = true;

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Asset", meta = (ToolTip = "Texture output folder relative to the parent of the source Static Mesh folder. For a mesh in /Game/Trees/Meshes, the default creates textures in /Game/Trees/Textures."))
	FString TextureOutputFolderName = TEXT("Textures");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Asset", meta = (ToolTip = "Material instance output folder relative to the parent of the source Static Mesh folder. For a mesh in /Game/Trees/Meshes, the default creates materials in /Game/Trees/Materials."))
	FString MaterialOutputFolderName = TEXT("Materials");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Asset", meta = (DisplayName = "Place Assets Near Replaced LOD Assets", ToolTip = "With Replace LOD, creates the material next to the target LOD's materials and the textures in the nearest texture folder they reference. Uses the configured output folders when none is found."))
	bool bPlaceGeneratedAssetsNearReplacedLODAssets = true;

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Asset", meta = (ToolTip = "Prefix added before the source Static Mesh name for every generated atlas texture."))
	FString TextureNamePrefix = TEXT("T_");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Asset", meta = (ToolTip = "Suffix added after the source Static Mesh name for the generated BaseColor/AlphaMask atlas texture, for example T_Tree_Billboard_DA."))
	FString BaseColorAlphaMaskTextureSuffix = TEXT("_Billboard_DA");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Asset", meta = (ToolTip = "Suffix added after the source Static Mesh name for the generated octahedral normal, trunk/leaf classification, and shared-depth atlas texture, for example T_Tree_Billboard_NR."))
	FString NormalMaskDepthTextureSuffix = TEXT("_Billboard_NR");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Asset", meta = (ToolTip = "Prefix added before the source Static Mesh name for the generated material instance."))
	FString MaterialInstanceNamePrefix = TEXT("MI_");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Asset", meta = (ToolTip = "Suffix added after the source Static Mesh name for the generated material instance, for example MI_Tree_Billboard."))
	FString MaterialInstanceNameSuffix = TEXT("_Billboard");

	UPROPERTY(config, EditAnywhere, Category = "Material", meta = (DisplayName = "Parent Material Instance", ToolTip = "Generated proxy materials are new child Material Instance Constants whose Parent is this instance."))
	TSoftObjectPtr<UMaterialInstanceConstant> MaterialInstanceTemplate;

	UPROPERTY(config, EditAnywhere, Category = "Material|Source Bake Override", meta = (DisplayName = "Override Static Switches During Bake", ToolTip = "Applies the listed static switch overrides to temporary copies of the source materials during the bake. A switch a material lacks is skipped with a warning. Source material assets are not modified."))
	bool bOverrideBakeStaticSwitch = false;

	UPROPERTY(config, EditAnywhere, Category = "Material|Source Bake Override", meta = (DisplayName = "Static Switch Overrides", EditCondition = "bOverrideBakeStaticSwitch", EditConditionHides, ToolTip = "Global static switches and their temporary Bake values. Each switch may appear only once. A missing switch warns and is skipped for that material."))
	TArray<FFoliageBakerBakeStaticSwitchOverride> BakeStaticSwitchOverrides = {
		FFoliageBakerBakeStaticSwitchOverride()
	};

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Material", meta = (DisplayName = "Base Color / Alpha Mask Parameter", ToolTip = "Texture parameter receiving BaseColor RGB and AlphaMask in A. The default parent-material parameter name remains ColorOpacity."))
	FName ColorAtlasTextureParameterName = TEXT("ColorOpacity");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Material", meta = (DisplayName = "Normal / Mask / Depth Parameter", ToolTip = "Texture parameter receiving the octahedral Normal RG, trunk/leaf classification B, and shared linear depth A. The default parent-material parameter name remains NormalMask."))
	FName NormalMaskDepthTextureParameterName = TEXT("NormalMask");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Material", meta = (DisplayName = "Depth Bounds Scale Parameter", ToolTip = "Scalar parameter receiving the baked depth half extent in source-local centimeters. Runtime instance scaling is applied in the material."))
	FName DepthBoundsScaleParameterName = TEXT("DepthBoundsScale");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Material", meta = (DisplayName = "Leaf Roughness Parameter", ToolTip = "Scalar parameter receiving the average baked Roughness of visible leaf pixels when valid leaf pixels exist."))
	FName LeafRoughnessParameterName = TEXT("LeafRoughness");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Material", meta = (DisplayName = "Leaf Specular Parameter", ToolTip = "Scalar parameter receiving the average baked Specular of visible leaf pixels when valid leaf pixels exist."))
	FName LeafSpecularParameterName = TEXT("LeafSpecular");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Material", meta = (DisplayName = "Trunk Roughness Parameter", ToolTip = "Scalar parameter receiving the average baked Roughness of visible trunk pixels when valid trunk pixels exist."))
	FName TrunkRoughnessParameterName = TEXT("TrunkRoughness");

	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Material", meta = (DisplayName = "Trunk Specular Parameter", ToolTip = "Scalar parameter receiving the average baked Specular of visible trunk pixels when valid trunk pixels exist."))
	FName TrunkSpecularParameterName = TEXT("TrunkSpecular");
};
