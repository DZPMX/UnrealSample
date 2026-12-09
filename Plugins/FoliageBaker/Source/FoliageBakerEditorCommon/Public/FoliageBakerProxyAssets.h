#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerAssetBuilder.h"
#include "FoliageBakerMaterialResolver.h"
#include "FoliageBakerMeshOutputDialog.h"
#include "UObject/StrongObjectPtr.h"

class FFoliageBakerAssetTransaction;
class UFoliageBakerProxyBakeSettings;
class UStaticMesh;
class UTexture2D;

// Every Proxy Bake feature names and places its generated textures and
// material instance the same way, from its settings and from the preflight
// answers. These functions fill in that shared part; each feature adds the
// values that are its own.
namespace UE::FoliageBaker::ProxyAssets
{
	// The material parameters that receive the trunk and leaf roughness and
	// specular averages measured during a bake.
	FOLIAGEBAKEREDITORCOMMON_API MaterialResolver::FTrunkLeafMaterialParameterNames
	GetTrunkLeafParameterNames(const UFoliageBakerProxyBakeSettings& Settings);

	// Name, folder and existing-asset handling of one generated texture. The
	// caller sets its size, format and mip handling.
	FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerTextureAssetParams MakeTextureAssetParams(
		const UFoliageBakerProxyBakeSettings& Settings,
		const FFoliageBakerGeneratedAssetOutputFolders& OutputFolders,
		const FFoliageBakerExistingAssetDecision& AssetDecision,
		const FString& AssetNameSuffix);

	// Creates the BaseColor/AlphaMask atlas of a plane-card proxy.
	// AlphaMaskMipCoverageThreshold of 0 leaves the mip alpha unadjusted.
	FOLIAGEBAKEREDITORCOMMON_API TStrongObjectPtr<UTexture2D> CreateColorPlaneAtlasTexture(
		const UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const UFoliageBakerProxyBakeSettings& Settings,
		const FFoliageBakerGeneratedAssetOutputFolders& OutputFolders,
		const FFoliageBakerExistingAssetDecision& AssetDecision,
		float AlphaMaskMipCoverageThreshold,
		const TArray<FColor>& Pixels,
		const FIntPoint& AtlasSize,
		const TArray<PlaneCover::FPlaneProxyPlaneInfo>& PlaneInfos,
		FString& OutError);

	// Creates the Normal/Mask/Depth atlas of a plane-card proxy.
	FOLIAGEBAKEREDITORCOMMON_API TStrongObjectPtr<UTexture2D> CreateNormalPlaneAtlasTexture(
		const UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const UFoliageBakerProxyBakeSettings& Settings,
		const FFoliageBakerGeneratedAssetOutputFolders& OutputFolders,
		const FFoliageBakerExistingAssetDecision& AssetDecision,
		const TArray<FColor>& Pixels,
		const FIntPoint& AtlasSize,
		const TArray<PlaneCover::FPlaneProxyPlaneInfo>& PlaneInfos,
		FString& OutError);

	// Name, folder, existing-asset handling and the texture and trunk/leaf
	// parameter names of the generated material instance. The caller adds its
	// parameter values.
	FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerMaterialInstanceAssetParams MakeMaterialInstanceAssetParams(
		const UFoliageBakerProxyBakeSettings& Settings,
		const FFoliageBakerGeneratedAssetOutputFolders& OutputFolders,
		const FFoliageBakerExistingAssetDecision& AssetDecision);
}
