#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerAssetBuilder.h"
#include "FoliageBakerMeshOutputDialog.h"

class UFoliageBakerProxyBakeSettings;
class UStaticMesh;

enum class EFoliageBakerGeneratedAssetLocation : uint8
{
	Texture,
	Material
};

struct FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerGeneratedAssetSpec
{
	FString DisplayName;
	FString ConfiguredOutputFolder;
	FString AssetNamePrefix;
	FString AssetNameSuffix;
	EFoliageBakerGeneratedAssetLocation Location =
		EFoliageBakerGeneratedAssetLocation::Texture;
};

struct FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerProxyPreflightRequest
{
	FFoliageBakerSourceLODAssetParams SourceLODAssetParams;
	TArray<FFoliageBakerGeneratedAssetSpec> GeneratedAssets;
	FString SeparateMeshAssetSuffix;
	bool bPlaceGeneratedAssetsNearReplacedLODAssets = false;
};

struct FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerProxyPreflightResult
{
	FFoliageBakerMeshOutputSelection MeshOutputSelection;
	FFoliageBakerSourceLODAssetParams SourceLODAssetParams;
	FFoliageBakerGeneratedAssetOutputFolders OutputFolders;
	FFoliageBakerExistingAssetDecision ExistingAssetDecision;
	FString SeparateMeshAssetSuffix;
};

enum class EFoliageBakerProxyPreflightStatus : uint8
{
	Succeeded,
	Failed,
	Cancelled
};

class FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerProxyPreflight final
{
public:
	// The output plan every proxy feature shares: the enabled atlas textures
	// and the material instance, named by Settings. PRTShadowTextureSuffix is
	// set by a feature that bakes a PRTShadowTex atlas for these settings.
	static FFoliageBakerProxyPreflightRequest MakeRequest(
		const UFoliageBakerProxyBakeSettings& Settings,
		const FFoliageBakerSourceLODAssetParams& SourceLODAssetParams,
		const FString& SeparateMeshAssetSuffix,
		const TOptional<FString>& PRTShadowTextureSuffix);

	// Decides where one mesh's bake output goes before any bake work starts.
	// RemainingMeshCount is the number of queued meshes after this one, and
	// InOutBatchChoices carries the dialog answers the user chose to reuse for
	// them. Cancelled means the user closed a dialog without answering.
	static EFoliageBakerProxyPreflightStatus Run(
		const UStaticMesh& SourceStaticMesh,
		const FFoliageBakerProxyPreflightRequest& Request,
		int32 RemainingMeshCount,
		FFoliageBakerBatchOutputChoices& InOutBatchChoices,
		FFoliageBakerProxyPreflightResult& OutResult,
		FString& OutError);
};
