#pragma once

#include "CoreMinimal.h"
#include "Engine/TextureDefines.h"
#include "FoliageBakerMaterialResolver.h"
#include "FoliageBakerMeshOutput.h"
#include "FoliageBakerPlaneCover.h"
#include "UObject/StrongObjectPtr.h"

struct FMeshDescription;
class UMaterialInstanceConstant;
class UMaterialInterface;
class UStaticMesh;
class UTexture2D;


class FOLIAGEBAKERCORE_API FFoliageBakerAssetTransaction final
{
public:
	FFoliageBakerAssetTransaction() = default;
	~FFoliageBakerAssetTransaction();
	FFoliageBakerAssetTransaction(const FFoliageBakerAssetTransaction&) = delete;
	FFoliageBakerAssetTransaction& operator=(const FFoliageBakerAssetTransaction&) = delete;
	FFoliageBakerAssetTransaction(FFoliageBakerAssetTransaction&&) = delete;
	FFoliageBakerAssetTransaction& operator=(FFoliageBakerAssetTransaction&&) = delete;


	void Track(UObject& Asset);


	bool Snapshot(UObject& Asset, FString& OutError);


	void SnapshotMetadata(UObject& Asset, FName Key);

	void Commit();
	void Rollback();

private:
	struct FObjectSnapshot
	{
		TStrongObjectPtr<UObject> Original;
		TStrongObjectPtr<UObject> Backup;
		bool bPackageWasDirty = false;
		EObjectFlags ObjectFlags = RF_NoFlags;
	};

	struct FMetadataSnapshot
	{
		TStrongObjectPtr<UObject> Asset;
		FName Key = NAME_None;
		FString Value;
		bool bHadValue = false;
	};

	TArray<TStrongObjectPtr<UObject>> CreatedAssets;
	TArray<FObjectSnapshot> ObjectSnapshots;
	TArray<FMetadataSnapshot> MetadataSnapshots;
	bool bFinished = false;
};

enum class EFoliageBakerExistingAssetPolicy : uint8
{
	ReuseOrCreate,
	CreateOnly,
	CreateUnique
};

struct FOLIAGEBAKERCORE_API FFoliageBakerGeneratedAssetPath
{
	FString DisplayName;
	FString PackagePath;
	FString AssetNameStem;
	FString AssetNameSuffix;

	FString BuildAssetName(int32 AssetNameVersion = 0) const;
	FString BuildPackageName(int32 AssetNameVersion = 0) const;
	FString BuildObjectPath(int32 AssetNameVersion = 0) const;
};

struct FOLIAGEBAKERCORE_API FFoliageBakerGeneratedAssetOutputFolders
{
	// Long package paths such as /Game/Trees/Textures. Empty keeps the configured-folder behavior.
	FString TexturePackagePath;
	FString MaterialPackagePath;
};

enum class EFoliageBakerTextureMipMode : uint8
{
	Default,
	OctaNormalMaskDepth
};

struct FOLIAGEBAKERCORE_API FFoliageBakerTextureAssetParams
{
	FString OutputFolderName;
	FString OutputPackagePathOverride;
	FString AssetNamePrefix;
	FString AssetNameSuffix;
	int32 Width = 0;
	int32 Height = 0;
	TextureCompressionSettings CompressionSettings = TC_Default;
	TextureGroup LODGroup = TEXTUREGROUP_World;
	bool bSRGB = true;
	float AlphaMaskMipCoverageThreshold = 0.0f;
	// Mip-0 atlas regions that must be filtered independently before being assembled into each lower mip.
	TArray<FIntRect> MipTileRects;
	FColor MipBackgroundColor = FColor(0, 0, 0, 0);
	EFoliageBakerTextureMipMode MipMode = EFoliageBakerTextureMipMode::Default;
	// Padding RGB is always copied from the nearest independently filtered tile.
	// Keep this false for semantic alpha such as opacity, depth, or classification masks.
	bool bFillMipPaddingAlpha = false;
	FString EmptyPixelsError = TEXT("No texture pixels were generated.");
	EFoliageBakerExistingAssetPolicy ExistingAssetPolicy =
		EFoliageBakerExistingAssetPolicy::ReuseOrCreate;
	int32 AssetNameVersion = 0;
};

struct FOLIAGEBAKERCORE_API FFoliageBakerPlaneAtlasTextureAssetParams
{
	FString OutputFolderName;
	FString OutputPackagePathOverride;
	FString AssetNamePrefix;
	FString AssetNameSuffix;
	FColor MipBackgroundColor = FColor(0, 0, 0, 0);
	TextureCompressionSettings CompressionSettings = TC_Default;
	TextureGroup LODGroup = TEXTUREGROUP_World;
	bool bSRGB = true;
	float AlphaMaskMipCoverageThreshold = 0.0f;
	bool bFillMipPaddingAlpha = false;
	FString EmptyPixelsError = TEXT("No atlas pixels were generated.");
	EFoliageBakerExistingAssetPolicy ExistingAssetPolicy =
		EFoliageBakerExistingAssetPolicy::ReuseOrCreate;
	int32 AssetNameVersion = 0;
};

struct FOLIAGEBAKERCORE_API FFoliageBakerMaterialInstanceAssetParams
{
	struct FVectorParameterValue
	{
		FName ParameterName = NAME_None;
		FLinearColor Value = FLinearColor::Black;
	};

	struct FStaticSwitchParameterValue
	{
		FName ParameterName = NAME_None;
		bool bValue = false;
	};

	FString OutputFolderName;
	FString OutputPackagePathOverride;
	FString AssetNamePrefix;
	FString AssetNameSuffix;
	EFoliageBakerExistingAssetPolicy ExistingAssetPolicy = EFoliageBakerExistingAssetPolicy::ReuseOrCreate;
	int32 AssetNameVersion = 0;
	FName ColorAtlasTextureParameterName = NAME_None;
	FName NormalAtlasTextureParameterName = NAME_None;
	// A set but empty value disables PRT shadowing on the generated instance.
	TOptional<TStrongObjectPtr<UTexture2D>> PRTShadowTexture;
	TArray<UE::FoliageBaker::MaterialResolver::FMaterialScalarParameterValue> ScalarParameterValues;
	TArray<FVectorParameterValue> VectorParameterValues;
	TArray<FStaticSwitchParameterValue> StaticSwitchParameterValues;
	TArray<FName> OwnedScalarParameterNames;
	TOptional<bool> TwoSidedOverride;
};

struct FOLIAGEBAKERCORE_API FFoliageBakerStaticMeshAssetParams
{
	FString AssetNameSuffix;
	EFoliageBakerExistingAssetPolicy ExistingAssetPolicy = EFoliageBakerExistingAssetPolicy::ReuseOrCreate;
	int32 AssetNameVersion = 0;
	int32 DesiredUVChannelCount = 2;
	// Optional non-proxy material slots already referenced by the MeshDescription.
	TArray<FFoliageBakerMeshMaterialSlot> AdditionalMaterialSlots;
	bool bRecomputeNormals = false;
	bool bRecomputeTangents = false;
	int32 BaseLODModel = INDEX_NONE;
};

struct FOLIAGEBAKERCORE_API FFoliageBakerSourceLODAssetParams
{
	EFoliageBakerMeshAssetOutputMode OutputMode = EFoliageBakerMeshAssetOutputMode::AddToSourceMeshLOD;
	int32 RequestedReplaceLODIndex = INDEX_NONE;
	int32 SourceLODIndex = 0;
	int32 DesiredUVChannelCount = 2;
	// Optional non-proxy material slots already referenced by the MeshDescription.
	TArray<FFoliageBakerMeshMaterialSlot> AdditionalMaterialSlots;
	bool bRecomputeNormals = false;
	bool bRecomputeTangents = false;
	int32 BaseLODModel = INDEX_NONE;

	FName RebuildLODMetadataKey = NAME_None;
};


class FOLIAGEBAKERCORE_API FFoliageBakerAssetBuilder final
{
public:
	// The asset with this package and asset name when it exists, in memory or
	// on disk; otherwise null. A missing asset is the normal case before the
	// first bake, so it is looked up without the warning a plain load logs.
	static TStrongObjectPtr<UObject> LoadExistingAsset(
		const FString& PackageName,
		const FString& AssetName);

	static bool BuildGeneratedAssetPath(
		const UStaticMesh& SourceStaticMesh,
		const FString& ConfiguredOutputFolder,
		const FString& OutputPackagePathOverride,
		const FString& AssetNamePrefix,
		const FString& AssetNameSuffix,
		FFoliageBakerGeneratedAssetPath& OutAssetPath,
		FString& OutError);

	static bool BuildGeneratedStaticMeshAssetPath(
		const UStaticMesh& SourceStaticMesh,
		const FString& AssetNameSuffix,
		FFoliageBakerGeneratedAssetPath& OutAssetPath,
		FString& OutError);

	// Resolves folders from the materials actually used by the selected source LOD.
	// Material output follows those materials; texture output prefers their nearest project texture folder.
	static FFoliageBakerGeneratedAssetOutputFolders ResolveSourceLODAssetOutputFolders(
		const UStaticMesh& SourceStaticMesh,
		int32 LODIndex);

	static TStrongObjectPtr<UTexture2D> CreateTextureAsset(
		const UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const FFoliageBakerTextureAssetParams& Params,
		const TArray<FColor>& Pixels,
		FString& OutError);

	static TStrongObjectPtr<UTexture2D> CreatePlaneAtlasTextureAsset(
		const UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const FFoliageBakerPlaneAtlasTextureAssetParams& Params,
		const TArray<FColor>& Pixels,
		int32 AtlasWidth,
		int32 AtlasHeight,
		const TArray<UE::FoliageBaker::PlaneCover::FPlaneProxyPlaneInfo>& PlaneInfos,
		FString& OutError);

	static TStrongObjectPtr<UMaterialInstanceConstant> CreateMaterialInstanceAsset(
		const UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const FFoliageBakerMaterialInstanceAssetParams& Params,
		UMaterialInstanceConstant& TemplateMaterialInstance,
		const TStrongObjectPtr<UTexture2D>& ColorAtlasTexture,
		const TStrongObjectPtr<UTexture2D>& NormalAtlasTexture,
		FString& OutError);

	static TStrongObjectPtr<UStaticMesh> CreateStaticMeshAsset(
		const UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const FFoliageBakerStaticMeshAssetParams& Params,
		const FMeshDescription& MeshDescription,
		UMaterialInterface& ProxyMaterial,
		FString& OutError);

	static bool ValidateSourceMeshOutputTarget(
		const UStaticMesh& SourceStaticMesh,
		const FFoliageBakerSourceLODAssetParams& Params,
		FString& OutError);

	// Whether this LOD of a source Static Mesh is a proxy LOD the plugin
	// generated and still holds the generated mesh. A LOD the user has since
	// removed, reimported or replaced by hand is not one.
	static bool IsGeneratedSourceMeshLOD(
		const UStaticMesh& StaticMesh,
		int32 LODIndex);

	static bool InstallMeshDescriptionAsSourceMeshLOD(
		UStaticMesh& SourceStaticMesh,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const FFoliageBakerSourceLODAssetParams& Params,
		const FMeshDescription& MeshDescription,
		UMaterialInterface& ProxyMaterial,
		int32& OutLODIndex,
		FString& OutError);
};
