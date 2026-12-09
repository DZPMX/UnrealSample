#include "FoliageBakerProxyAssets.h"

#include "Engine/Texture2D.h"
#include "FoliageBakerProxyBakeSettings.h"

namespace
{
	// The two texture parameter structs of the asset builder carry the same
	// naming fields.
	template <typename TextureAssetParamsType>
	TextureAssetParamsType MakeNamedTextureAssetParams(
		const UFoliageBakerProxyBakeSettings& Settings,
		const FFoliageBakerGeneratedAssetOutputFolders& OutputFolders,
		const FFoliageBakerExistingAssetDecision& AssetDecision,
		const FString& AssetNameSuffix)
	{
		TextureAssetParamsType Params;
		Params.OutputFolderName = Settings.TextureOutputFolderName;
		Params.OutputPackagePathOverride = OutputFolders.TexturePackagePath;
		Params.AssetNamePrefix = Settings.TextureNamePrefix;
		Params.AssetNameSuffix = AssetNameSuffix;
		Params.ExistingAssetPolicy = AssetDecision.ExistingAssetPolicy;
		Params.AssetNameVersion = AssetDecision.AssetNameVersion;
		return Params;
	}
}

namespace UE::FoliageBaker::ProxyAssets
{
	MaterialResolver::FTrunkLeafMaterialParameterNames GetTrunkLeafParameterNames(
		const UFoliageBakerProxyBakeSettings& Settings)
	{
		MaterialResolver::FTrunkLeafMaterialParameterNames ParameterNames;
		ParameterNames.LeafRoughness = Settings.LeafRoughnessParameterName;
		ParameterNames.LeafSpecular = Settings.LeafSpecularParameterName;
		ParameterNames.TrunkRoughness = Settings.TrunkRoughnessParameterName;
		ParameterNames.TrunkSpecular = Settings.TrunkSpecularParameterName;
		return ParameterNames;
	}

	FFoliageBakerTextureAssetParams MakeTextureAssetParams(
		const UFoliageBakerProxyBakeSettings& Settings,
		const FFoliageBakerGeneratedAssetOutputFolders& OutputFolders,
		const FFoliageBakerExistingAssetDecision& AssetDecision,
		const FString& AssetNameSuffix)
	{
		return MakeNamedTextureAssetParams<FFoliageBakerTextureAssetParams>(
			Settings,
			OutputFolders,
			AssetDecision,
			AssetNameSuffix);
	}

	TStrongObjectPtr<UTexture2D> CreateColorPlaneAtlasTexture(
		const UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const UFoliageBakerProxyBakeSettings& Settings,
		const FFoliageBakerGeneratedAssetOutputFolders& OutputFolders,
		const FFoliageBakerExistingAssetDecision& AssetDecision,
		const float AlphaMaskMipCoverageThreshold,
		const TArray<FColor>& Pixels,
		const FIntPoint& AtlasSize,
		const TArray<PlaneCover::FPlaneProxyPlaneInfo>& PlaneInfos,
		FString& OutError)
	{
		FFoliageBakerPlaneAtlasTextureAssetParams Params =
			MakeNamedTextureAssetParams<FFoliageBakerPlaneAtlasTextureAssetParams>(
				Settings,
				OutputFolders,
				AssetDecision,
				Settings.BaseColorAlphaMaskTextureSuffix);
		Params.CompressionSettings = TC_BC7;
		Params.LODGroup = TEXTUREGROUP_World;
		Params.bSRGB = true;
		Params.AlphaMaskMipCoverageThreshold = AlphaMaskMipCoverageThreshold;
		return FFoliageBakerAssetBuilder::CreatePlaneAtlasTextureAsset(
			SourceStaticMesh,
			AssetTransaction,
			Params,
			Pixels,
			AtlasSize.X,
			AtlasSize.Y,
			PlaneInfos,
			OutError);
	}

	TStrongObjectPtr<UTexture2D> CreateNormalPlaneAtlasTexture(
		const UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const UFoliageBakerProxyBakeSettings& Settings,
		const FFoliageBakerGeneratedAssetOutputFolders& OutputFolders,
		const FFoliageBakerExistingAssetDecision& AssetDecision,
		const TArray<FColor>& Pixels,
		const FIntPoint& AtlasSize,
		const TArray<PlaneCover::FPlaneProxyPlaneInfo>& PlaneInfos,
		FString& OutError)
	{
		FFoliageBakerPlaneAtlasTextureAssetParams Params =
			MakeNamedTextureAssetParams<FFoliageBakerPlaneAtlasTextureAssetParams>(
				Settings,
				OutputFolders,
				AssetDecision,
				Settings.NormalMaskDepthTextureSuffix);
		Params.CompressionSettings = TC_BC7;
		// Empty texels keep a neutral normal and mid depth in every mip.
		Params.MipBackgroundColor = FColor(128, 128, 0, 128);
		Params.LODGroup = TEXTUREGROUP_WorldNormalMap;
		Params.bSRGB = false;
		Params.EmptyPixelsError = TEXT("No normal atlas pixels were generated.");
		return FFoliageBakerAssetBuilder::CreatePlaneAtlasTextureAsset(
			SourceStaticMesh,
			AssetTransaction,
			Params,
			Pixels,
			AtlasSize.X,
			AtlasSize.Y,
			PlaneInfos,
			OutError);
	}

	FFoliageBakerMaterialInstanceAssetParams MakeMaterialInstanceAssetParams(
		const UFoliageBakerProxyBakeSettings& Settings,
		const FFoliageBakerGeneratedAssetOutputFolders& OutputFolders,
		const FFoliageBakerExistingAssetDecision& AssetDecision)
	{
		FFoliageBakerMaterialInstanceAssetParams Params;
		Params.OutputFolderName = Settings.MaterialOutputFolderName;
		Params.OutputPackagePathOverride = OutputFolders.MaterialPackagePath;
		Params.AssetNamePrefix = Settings.MaterialInstanceNamePrefix;
		Params.AssetNameSuffix = Settings.MaterialInstanceNameSuffix;
		Params.ExistingAssetPolicy = AssetDecision.ExistingAssetPolicy;
		Params.AssetNameVersion = AssetDecision.AssetNameVersion;
		Params.ColorAtlasTextureParameterName =
			Settings.ColorAtlasTextureParameterName;
		Params.NormalAtlasTextureParameterName =
			Settings.NormalMaskDepthTextureParameterName;
		Params.OwnedScalarParameterNames = {
			Settings.LeafRoughnessParameterName,
			Settings.LeafSpecularParameterName,
			Settings.TrunkRoughnessParameterName,
			Settings.TrunkSpecularParameterName
		};
		return Params;
	}
}
