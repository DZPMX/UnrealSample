#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerAssetBuilder.h"
#include "FoliageBakerMaterialResolver.h"
#include "FoliageBakerMeshOutput.h"
#include "FoliageBakerPlaneCover.h"
#include "UObject/StrongObjectPtr.h"

class FFoliageBakerAssetTransaction;
class UFoliageBakerProxyBakeSettings;
class UMaterialInstanceConstant;
class UStaticMesh;
class UTexture2D;
struct FFoliageBakerProxyPreflightResult;
struct FMeshDescription;

// Every Proxy Bake feature writes its output the same way: the atlas textures
// it baked, a child of the Parent Material Instance that samples them, and the
// proxy mesh, either as its own Static Mesh asset or as a LOD of the source
// Static Mesh. Names, folders and the mesh destination come from the settings
// and the preflight answers. A bake writes its textures and material instance
// first and its proxy mesh second, both into its own asset transaction, and
// commits that transaction once everything is written. Each feature supplies
// what is its own: the baked atlas, its material parameter values and the
// proxy mesh.
namespace UE::FoliageBaker::ProxyAssets
{
	// The PRTShadowTex output of a bake.
	struct FPRTShadowTexAtlas
	{
		FString AssetNameSuffix;
		// Size of the written texture. Every atlas tile is resampled to its
		// share of this size.
		FIntPoint TextureSize = FIntPoint::ZeroValue;
		// PRT coefficients at the full atlas size.
		TArray<FColor> Pixels;
	};

	// The atlas a bake produced: its size, its tiles and the pixels of each
	// texture output. Every tile is mip filtered on its own. An output that is
	// not set is not written.
	struct FBakedAtlas
	{
		FIntPoint Size = FIntPoint::ZeroValue;
		TArray<PlaneCover::FPlaneProxyPlaneInfo> Tiles;
		// RGB BaseColor, A alpha mask.
		TOptional<TArray<FColor>> BaseColorAlphaMaskPixels;
		// Fraction of covered mip-0 alpha mask texels a lower mip texel needs
		// to stay covered. 0 leaves the mip alpha unadjusted.
		float AlphaMaskMipCoverageThreshold = 0.0f;
		// RG octahedral normal, B trunk/leaf mask, A linear depth.
		TOptional<TArray<FColor>> NormalMaskDepthPixels;
		TOptional<FPRTShadowTexAtlas> PRTShadowTex;
	};

	// What a bake sets on its material instance besides the atlas textures.
	struct FMaterialRecipe
	{
		// Trunk and leaf roughness and specular measured during the bake. They
		// go to the trunk/leaf parameters named in the settings.
		MaterialResolver::FTrunkLeafMaterialAverages TrunkLeafAverages;
		// Set after the trunk/leaf values.
		TArray<MaterialResolver::FMaterialScalarParameterValue> ScalarParameterValues;
		TArray<FFoliageBakerMaterialInstanceAssetParams::FVectorParameterValue> VectorParameterValues;
		TArray<FFoliageBakerMaterialInstanceAssetParams::FStaticSwitchParameterValue> StaticSwitchParameterValues;
		TOptional<bool> TwoSidedOverride;
		// Whether the bake decides the instance's PRT shadowing: on with the
		// PRTShadowTex it wrote, off without one. Otherwise the instance keeps
		// the PRT shadowing of its parent.
		bool bSetsPRTShadowing = false;
	};

	// The assets one bake wrote.
	struct FWrittenAssets
	{
		TStrongObjectPtr<UTexture2D> BaseColorAlphaMaskTexture;
		TStrongObjectPtr<UTexture2D> NormalMaskDepthTexture;
		TStrongObjectPtr<UTexture2D> PRTShadowTexture;
		TStrongObjectPtr<UMaterialInstanceConstant> MaterialInstance;
		// The separate proxy mesh asset, or the source Static Mesh that
		// received the proxy LOD.
		TStrongObjectPtr<UStaticMesh> ProxyMesh;
		EFoliageBakerMeshAssetOutputMode MeshOutputMode =
			EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset;
		// The source mesh LOD that received the proxy; INDEX_NONE for a
		// separate mesh asset.
		int32 SourceMeshLODIndex = INDEX_NONE;
	};

	// The material parameters that receive the trunk and leaf roughness and
	// specular averages measured during a bake.
	FOLIAGEBAKEREDITORCOMMON_API MaterialResolver::FTrunkLeafMaterialParameterNames
	GetTrunkLeafParameterNames(const UFoliageBakerProxyBakeSettings& Settings);

	// Writes the textures of Atlas that are set, BaseColor/AlphaMask first,
	// then Normal/Mask/Depth and PRTShadowTex, and then the material instance
	// that samples them, a child of MaterialTemplate. Fills the texture and
	// material instance fields of OutAssets.
	FOLIAGEBAKEREDITORCOMMON_API bool WriteMaterialAssets(
		const UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const UFoliageBakerProxyBakeSettings& Settings,
		const FFoliageBakerProxyPreflightResult& PreflightResult,
		UMaterialInstanceConstant& MaterialTemplate,
		const FBakedAtlas& Atlas,
		const FMaterialRecipe& Recipe,
		FWrittenAssets& OutAssets,
		FString& OutError);

	// Writes MeshDescription where the preflight decided, with the material
	// instance of InOutAssets as its proxy material, and fills the mesh fields
	// of InOutAssets. Either destination keeps UVChannelCount UV channels and
	// takes normal and tangent recomputation and the base LOD model from the
	// preflight's Source LOD asset params. AdditionalMaterialSlots are the
	// slots of retained source geometry that MeshDescription references.
	FOLIAGEBAKEREDITORCOMMON_API bool WriteProxyMesh(
		UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const FFoliageBakerProxyPreflightResult& PreflightResult,
		const FMeshDescription& MeshDescription,
		int32 UVChannelCount,
		const TArray<FFoliageBakerMeshMaterialSlot>& AdditionalMaterialSlots,
		FWrittenAssets& InOutAssets,
		FString& OutError);

	// The assets a bake created or rebaked, in the order its result lists
	// them: the separate proxy mesh, the textures, the material instance.
	FOLIAGEBAKEREDITORCOMMON_API TArray<TStrongObjectPtr<UObject>> ListCreatedAssets(
		const FWrittenAssets& Assets);
}
