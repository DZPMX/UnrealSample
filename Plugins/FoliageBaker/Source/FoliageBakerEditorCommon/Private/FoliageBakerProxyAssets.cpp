#include "FoliageBakerProxyAssets.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "FoliageBakerPRTShadow.h"
#include "FoliageBakerProxyBakeSettings.h"
#include "FoliageBakerProxyPreflight.h"
#include "Materials/MaterialInstanceConstant.h"

namespace UE::FoliageBaker::ProxyAssets
{
	namespace
	{
		// The two texture parameter structs of the asset builder carry the same
		// naming fields.
		template <typename TextureAssetParamsType>
		TextureAssetParamsType MakeNamedTextureAssetParams(
			const UFoliageBakerProxyBakeSettings& Settings,
			const FFoliageBakerProxyPreflightResult& PreflightResult,
			const FString& AssetNameSuffix)
		{
			TextureAssetParamsType Params;
			Params.OutputFolderName = Settings.TextureOutputFolderName;
			Params.OutputPackagePathOverride =
				PreflightResult.OutputFolders.TexturePackagePath;
			Params.AssetNamePrefix = Settings.TextureNamePrefix;
			Params.AssetNameSuffix = AssetNameSuffix;
			Params.ExistingAssetPolicy =
				PreflightResult.ExistingAssetDecision.ExistingAssetPolicy;
			Params.AssetNameVersion =
				PreflightResult.ExistingAssetDecision.AssetNameVersion;
			return Params;
		}

		TStrongObjectPtr<UTexture2D> CreateBaseColorAlphaMaskTexture(
			const UStaticMesh& SourceStaticMesh,
			FFoliageBakerAssetTransaction& AssetTransaction,
			const UFoliageBakerProxyBakeSettings& Settings,
			const FFoliageBakerProxyPreflightResult& PreflightResult,
			const FBakedAtlas& Atlas,
			FString& OutError)
		{
			FFoliageBakerPlaneAtlasTextureAssetParams Params =
				MakeNamedTextureAssetParams<FFoliageBakerPlaneAtlasTextureAssetParams>(
					Settings,
					PreflightResult,
					Settings.BaseColorAlphaMaskTextureSuffix);
			Params.CompressionSettings = TC_BC7;
			Params.LODGroup = TEXTUREGROUP_World;
			Params.bSRGB = true;
			Params.AlphaMaskMipCoverageThreshold =
				Atlas.AlphaMaskMipCoverageThreshold;
			return FFoliageBakerAssetBuilder::CreatePlaneAtlasTextureAsset(
				SourceStaticMesh,
				AssetTransaction,
				Params,
				Atlas.BaseColorAlphaMaskPixels.GetValue(),
				Atlas.Size.X,
				Atlas.Size.Y,
				Atlas.Tiles,
				OutError);
		}

		TStrongObjectPtr<UTexture2D> CreateNormalMaskDepthTexture(
			const UStaticMesh& SourceStaticMesh,
			FFoliageBakerAssetTransaction& AssetTransaction,
			const UFoliageBakerProxyBakeSettings& Settings,
			const FFoliageBakerProxyPreflightResult& PreflightResult,
			const FBakedAtlas& Atlas,
			FString& OutError)
		{
			FFoliageBakerPlaneAtlasTextureAssetParams Params =
				MakeNamedTextureAssetParams<FFoliageBakerPlaneAtlasTextureAssetParams>(
					Settings,
					PreflightResult,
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
				Atlas.NormalMaskDepthPixels.GetValue(),
				Atlas.Size.X,
				Atlas.Size.Y,
				Atlas.Tiles,
				OutError);
		}

		TStrongObjectPtr<UTexture2D> CreatePRTShadowTexture(
			const UStaticMesh& SourceStaticMesh,
			FFoliageBakerAssetTransaction& AssetTransaction,
			const UFoliageBakerProxyBakeSettings& Settings,
			const FFoliageBakerProxyPreflightResult& PreflightResult,
			const FBakedAtlas& Atlas,
			FString& OutError)
		{
			const FPRTShadowTexAtlas& PRTShadowTex = Atlas.PRTShadowTex.GetValue();
			FFoliageBakerTextureAssetParams Params =
				MakeNamedTextureAssetParams<FFoliageBakerTextureAssetParams>(
					Settings,
					PreflightResult,
					PRTShadowTex.AssetNameSuffix);
			Params.Width = PRTShadowTex.TextureSize.X;
			Params.Height = PRTShadowTex.TextureSize.Y;
			return PRTShadow::CreateAtlasTextureAsset(
				SourceStaticMesh,
				AssetTransaction,
				MoveTemp(Params),
				PRTShadowTex.Pixels,
				Atlas.Size,
				Atlas.Tiles,
				OutError);
		}

		TStrongObjectPtr<UMaterialInstanceConstant> CreateMaterialInstance(
			const UStaticMesh& SourceStaticMesh,
			FFoliageBakerAssetTransaction& AssetTransaction,
			const UFoliageBakerProxyBakeSettings& Settings,
			const FFoliageBakerProxyPreflightResult& PreflightResult,
			UMaterialInstanceConstant& MaterialTemplate,
			const FMaterialRecipe& Recipe,
			const FWrittenAssets& Textures,
			FString& OutError)
		{
			FFoliageBakerMaterialInstanceAssetParams Params;
			Params.OutputFolderName = Settings.MaterialOutputFolderName;
			Params.OutputPackagePathOverride =
				PreflightResult.OutputFolders.MaterialPackagePath;
			Params.AssetNamePrefix = Settings.MaterialInstanceNamePrefix;
			Params.AssetNameSuffix = Settings.MaterialInstanceNameSuffix;
			Params.ExistingAssetPolicy =
				PreflightResult.ExistingAssetDecision.ExistingAssetPolicy;
			Params.AssetNameVersion =
				PreflightResult.ExistingAssetDecision.AssetNameVersion;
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
			if (Recipe.bSetsPRTShadowing)
			{
				Params.PRTShadowTexture.Emplace(Textures.PRTShadowTexture);
			}
			if (!MaterialResolver::ResolveTrunkLeafMaterialScalarParameters(
					Recipe.TrunkLeafAverages,
					GetTrunkLeafParameterNames(Settings),
					Params.ScalarParameterValues,
					OutError))
			{
				return nullptr;
			}
			Params.ScalarParameterValues.Append(Recipe.ScalarParameterValues);
			Params.VectorParameterValues = Recipe.VectorParameterValues;
			Params.StaticSwitchParameterValues = Recipe.StaticSwitchParameterValues;
			Params.TwoSidedOverride = Recipe.TwoSidedOverride;
			return FFoliageBakerAssetBuilder::CreateMaterialInstanceAsset(
				SourceStaticMesh,
				AssetTransaction,
				Params,
				MaterialTemplate,
				Textures.BaseColorAlphaMaskTexture,
				Textures.NormalMaskDepthTexture,
				OutError);
		}

		template <typename AssetType>
		void AddCreatedAsset(
			const TStrongObjectPtr<AssetType>& Asset,
			TArray<TStrongObjectPtr<UObject>>& InOutCreatedAssets)
		{
			if (Asset)
			{
				InOutCreatedAssets.AddUnique(TStrongObjectPtr<UObject>(Asset.Get()));
			}
		}
	}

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

	bool WriteMaterialAssets(
		const UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const UFoliageBakerProxyBakeSettings& Settings,
		const FFoliageBakerProxyPreflightResult& PreflightResult,
		UMaterialInstanceConstant& MaterialTemplate,
		const FBakedAtlas& Atlas,
		const FMaterialRecipe& Recipe,
		FWrittenAssets& OutAssets,
		FString& OutError)
	{
		if (Atlas.BaseColorAlphaMaskPixels.IsSet())
		{
			OutAssets.BaseColorAlphaMaskTexture = CreateBaseColorAlphaMaskTexture(
				SourceStaticMesh,
				AssetTransaction,
				Settings,
				PreflightResult,
				Atlas,
				OutError);
			if (!OutAssets.BaseColorAlphaMaskTexture)
			{
				return false;
			}
		}

		if (Atlas.NormalMaskDepthPixels.IsSet())
		{
			OutAssets.NormalMaskDepthTexture = CreateNormalMaskDepthTexture(
				SourceStaticMesh,
				AssetTransaction,
				Settings,
				PreflightResult,
				Atlas,
				OutError);
			if (!OutAssets.NormalMaskDepthTexture)
			{
				return false;
			}
		}

		if (Atlas.PRTShadowTex.IsSet())
		{
			OutAssets.PRTShadowTexture = CreatePRTShadowTexture(
				SourceStaticMesh,
				AssetTransaction,
				Settings,
				PreflightResult,
				Atlas,
				OutError);
			if (!OutAssets.PRTShadowTexture)
			{
				return false;
			}
		}

		OutAssets.MaterialInstance = CreateMaterialInstance(
			SourceStaticMesh,
			AssetTransaction,
			Settings,
			PreflightResult,
			MaterialTemplate,
			Recipe,
			OutAssets,
			OutError);
		return OutAssets.MaterialInstance.IsValid();
	}

	bool WriteProxyMesh(
		UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const FFoliageBakerProxyPreflightResult& PreflightResult,
		const FMeshDescription& MeshDescription,
		const int32 UVChannelCount,
		const TArray<FFoliageBakerMeshMaterialSlot>& AdditionalMaterialSlots,
		FWrittenAssets& InOutAssets,
		FString& OutError)
	{
		const FFoliageBakerSourceLODAssetParams& ProxyMeshParams =
			PreflightResult.SourceLODAssetParams;
		InOutAssets.MeshOutputMode = PreflightResult.MeshOutputSelection.OutputMode;
		if (InOutAssets.MeshOutputMode == EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset)
		{
			FFoliageBakerStaticMeshAssetParams MeshParams;
			MeshParams.AssetNameSuffix = PreflightResult.SeparateMeshAssetSuffix;
			MeshParams.ExistingAssetPolicy =
				PreflightResult.ExistingAssetDecision.ExistingAssetPolicy;
			MeshParams.AssetNameVersion =
				PreflightResult.ExistingAssetDecision.AssetNameVersion;
			MeshParams.DesiredUVChannelCount = UVChannelCount;
			MeshParams.AdditionalMaterialSlots = AdditionalMaterialSlots;
			MeshParams.bRecomputeNormals = ProxyMeshParams.bRecomputeNormals;
			MeshParams.bRecomputeTangents = ProxyMeshParams.bRecomputeTangents;
			MeshParams.BaseLODModel = ProxyMeshParams.BaseLODModel;
			InOutAssets.ProxyMesh = FFoliageBakerAssetBuilder::CreateStaticMeshAsset(
				SourceStaticMesh,
				AssetTransaction,
				MeshParams,
				MeshDescription,
				*InOutAssets.MaterialInstance,
				OutError);
			return InOutAssets.ProxyMesh.IsValid();
		}

		FFoliageBakerSourceLODAssetParams LODParams = ProxyMeshParams;
		LODParams.DesiredUVChannelCount = UVChannelCount;
		LODParams.AdditionalMaterialSlots = AdditionalMaterialSlots;
		int32 InstalledLODIndex = INDEX_NONE;
		if (!FFoliageBakerAssetBuilder::InstallMeshDescriptionAsSourceMeshLOD(
				SourceStaticMesh,
				AssetTransaction,
				LODParams,
				MeshDescription,
				*InOutAssets.MaterialInstance,
				InstalledLODIndex,
				OutError))
		{
			return false;
		}
		InOutAssets.ProxyMesh.Reset(&SourceStaticMesh);
		InOutAssets.SourceMeshLODIndex = InstalledLODIndex;
		return true;
	}

	TArray<TStrongObjectPtr<UObject>> ListCreatedAssets(const FWrittenAssets& Assets)
	{
		TArray<TStrongObjectPtr<UObject>> CreatedAssets;
		// With an Add/Replace LOD output the proxy mesh is the source Static
		// Mesh itself, which the bake changed but did not create.
		if (Assets.MeshOutputMode == EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset)
		{
			AddCreatedAsset(Assets.ProxyMesh, CreatedAssets);
		}
		AddCreatedAsset(Assets.BaseColorAlphaMaskTexture, CreatedAssets);
		AddCreatedAsset(Assets.NormalMaskDepthTexture, CreatedAssets);
		AddCreatedAsset(Assets.PRTShadowTexture, CreatedAssets);
		AddCreatedAsset(Assets.MaterialInstance, CreatedAssets);
		return CreatedAssets;
	}
}
