#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerMaskedMaterialBaker.h"
#include "FoliageBakerPlaneCover.h"

class UStaticMesh;

struct FOLIAGEBAKERCORE_API FFoliageBakerSourceMeshData
{
	int32 SourceLODIndex = INDEX_NONE;
	// Selected-LOD source geometry without World Position Offset. Proxy bakes
	// fit, frame and rasterize these positions.
	FBoxSphereBounds SourceLODBounds = FBoxSphereBounds(ForceInitToZero);
	TArray<UE::FoliageBaker::PlaneCover::FSourceTriangle> Triangles;
	FFoliageBakerBakeMaterialOverrideSet BakeMaterialOverrides;
};

class FOLIAGEBAKERCORE_API FFoliageBakerSourceMeshReader final
{
public:
	static bool ValidateSourceLOD(
		const UStaticMesh& StaticMesh,
		int32 SourceLODIndex,
		FString& OutError);

	static bool Read(
		const UStaticMesh& StaticMesh,
		int32 SourceLODIndex,
		bool bOverrideBakeStaticSwitch,
		TConstArrayView<FFoliageBakerBakeStaticSwitchOverride> BakeStaticSwitchOverrides,
		FFoliageBakerSourceMeshData& OutData,
		FString& OutError);

	/** Both callers pass at least one triangle, so the box is always valid. */
	static void ComputeBounds(
		const TArray<UE::FoliageBaker::PlaneCover::FSourceTriangle>& Triangles,
		FBoxSphereBounds& OutBounds);
};
