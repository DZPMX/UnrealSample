#pragma once

#include "CoreMinimal.h"
#include "MaterialBakingStructures.h"
#include "MeshDescription.h"
#include "UObject/StrongObjectPtr.h"

#include "FoliageBakerMaskedMaterialBaker.generated.h"

class UMaterialInterface;
class UStaticMesh;

USTRUCT()
struct FOLIAGEBAKERCORE_API FFoliageBakerBakeStaticSwitchOverride
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Static Switch Override", meta = (DisplayName = "Parameter", ToolTip = "Name of a Global static switch parameter to override on selected-LOD source materials during Bake."))
	FName ParameterName = TEXT("EnableBake");

	UPROPERTY(EditAnywhere, Category = "Static Switch Override", meta = (DisplayName = "Value", ToolTip = "Temporary value used by this source material branch during Bake."))
	bool bValue = true;
};

/**
 * Holds the material each referenced material slot of the source mesh is baked
 * with: the slot's material, the engine's default surface material for an empty
 * slot, or a transient child material instance that overrides Global static
 * switches without modifying any source material asset.
 */
class FOLIAGEBAKERCORE_API FFoliageBakerBakeMaterialOverrideSet final
{
public:
	bool Build(
		const UStaticMesh& SourceStaticMesh,
		TConstArrayView<int32> ReferencedMaterialIndices,
		bool bEnableStaticSwitchOverrides,
		TConstArrayView<FFoliageBakerBakeStaticSwitchOverride> InStaticSwitchOverrides,
		FString& OutError);

	/** The material to bake with for one of the material slots given to Build. */
	TStrongObjectPtr<UMaterialInterface> ResolveMaterial(int32 MaterialIndex) const;
	FString BuildReportDetails() const;

private:
	TMap<int32, TStrongObjectPtr<UMaterialInterface>> BakeMaterialsByIndex;
	bool bEnabled = false;
	TArray<FFoliageBakerBakeStaticSwitchOverride> StaticSwitchOverrides;
	int32 ReferencedMaterialCount = 0;
	int32 OverriddenMaterialCount = 0;
	int32 AppliedStaticSwitchOverrideCount = 0;
	TMap<FName, TArray<FString>> MissingParameterMaterialNames;
};

struct FOLIAGEBAKERCORE_API FFoliageBakerDepthCorrectTileMaterialInput
{
	FFoliageBakerDepthCorrectTileMaterialInput() = default;
	FFoliageBakerDepthCorrectTileMaterialInput(
		const FFoliageBakerDepthCorrectTileMaterialInput&) = delete;
	FFoliageBakerDepthCorrectTileMaterialInput& operator=(
		const FFoliageBakerDepthCorrectTileMaterialInput&) = delete;
	FFoliageBakerDepthCorrectTileMaterialInput(
		FFoliageBakerDepthCorrectTileMaterialInput&&) = default;
	FFoliageBakerDepthCorrectTileMaterialInput& operator=(
		FFoliageBakerDepthCorrectTileMaterialInput&&) = default;

	TStrongObjectPtr<UMaterialInterface> MaterialInterface;
	TUniquePtr<FMeshDescription> MeshDescription;
	FMeshData MeshSettings;
	TArray<int32> RasterSourceTriangleIndices;
};

struct FOLIAGEBAKERCORE_API FFoliageBakerDepthCorrectTileRequest
{
	FFoliageBakerDepthCorrectTileRequest() = default;
	FFoliageBakerDepthCorrectTileRequest(
		const FFoliageBakerDepthCorrectTileRequest&) = delete;
	FFoliageBakerDepthCorrectTileRequest& operator=(
		const FFoliageBakerDepthCorrectTileRequest&) = delete;
	FFoliageBakerDepthCorrectTileRequest(
		FFoliageBakerDepthCorrectTileRequest&&) = default;
	FFoliageBakerDepthCorrectTileRequest& operator=(
		FFoliageBakerDepthCorrectTileRequest&&) = default;

	FIntPoint TextureSize = FIntPoint::ZeroValue;
	FVector CaptureRayDirection = FVector::ZeroVector;
	FVector ProjectionAxisU = FVector::ZeroVector;
	FVector ProjectionAxisV = FVector::ZeroVector;
	double ProjectionMinU = 0.0;
	double ProjectionMaxU = 0.0;
	double ProjectionMinV = 0.0;
	double ProjectionMaxV = 0.0;
	FBoxSphereBounds SourceBounds = FBoxSphereBounds(ForceInitToZero);
	TArray<FFoliageBakerDepthCorrectTileMaterialInput> Materials;
	bool bFlipProjectionV = false;
	bool bBakeBaseColor = true;
	bool bBakeObjectSpaceNormal = true;
	bool bBakeRoughnessSpecular = false;
};

struct FOLIAGEBAKERCORE_API FFoliageBakerDepthCorrectTileResult
{
	TArray<FColor> BaseColor;
	TArray<FColor> ObjectSpaceNormal;
	TArray<FColor> Roughness;
	TArray<FColor> Specular;
	// RGB: one-based source triangle ID; A: source-bounds linear depth, near 1 / far 0.
	TArray<FColor> SourceTriangleIdAndDepth;
};

/**
 * Renders projected material data through the source material's real masked
 * base-pass path. The output modes therefore use the real OpacityMask graph,
 * OpacityMaskClipValue and two-sided facing. Bake GameTime and RealTime are
 * fixed at zero, while material World Position Offset and Displacement remain
 * disabled, so captures use the source positions.
 *
 * This intentionally lives in FoliageBakerCore so all proxy generators can
 * share it without modifying Engine MaterialBaking sources.
 */
class FOLIAGEBAKERCORE_API FFoliageBakerMaskedMaterialBaker final
{
public:
	static bool BakeDepthCorrectTile(
		const FFoliageBakerDepthCorrectTileRequest& Request,
		FFoliageBakerDepthCorrectTileResult& OutResult,
		FString& OutError);

	/** Returns INDEX_NONE for the reserved uncovered value or malformed data. */
	static int32 DecodeSourceTriangleId(const FColor& EncodedTriangleId);
};
