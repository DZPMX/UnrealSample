#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerMeshOutput.h"
#include "UObject/StrongObjectPtr.h"

class UFoliageBakerBillboardCloudsSettings;
class UMaterialInstanceConstant;
class UStaticMesh;
struct FFoliageBakerProxyPreflightRequest;
struct FFoliageBakerProxyPreflightResult;

struct FFoliageBakerBillboardCloudsBakeResult
{
	bool bSucceeded = false;
	TArray<TStrongObjectPtr<UObject>> CreatedAssets;
	FString Report;
};

class FFoliageBakerBillboardCloudsBaker final
{
public:
	static bool HasAnyAtlasOutput(
		const UFoliageBakerBillboardCloudsSettings& Settings);

	// The output plan a bake of Settings needs settled before it starts.
	static FFoliageBakerProxyPreflightRequest BuildPreflightRequest(
		const UFoliageBakerBillboardCloudsSettings& Settings);

	// PreflightResult is the settled output plan for StaticMesh.
	static FFoliageBakerBillboardCloudsBakeResult Bake(
		UStaticMesh& StaticMesh,
		UMaterialInstanceConstant& MaterialTemplate,
		const UFoliageBakerBillboardCloudsSettings& Settings,
		const FFoliageBakerProxyPreflightResult& PreflightResult);
};
