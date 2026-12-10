#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"

class UMaterialInstanceConstant;
class UStaticMesh;
class UFoliageBakerImpostorSettings;
struct FFoliageBakerProxyPreflightRequest;
struct FFoliageBakerProxyPreflightResult;

struct FFoliageBakerImpostorBakeResult
{
	bool bSucceeded = false;
	TArray<TStrongObjectPtr<UObject>> CreatedAssets;
	FString Report;
};

class FFoliageBakerImpostorBaker final
{
public:
	// The output plan a bake of Settings needs settled before it starts.
	static FFoliageBakerProxyPreflightRequest BuildPreflightRequest(
		const UFoliageBakerImpostorSettings& Settings);

	// PreflightResult is the settled output plan for SourceStaticMesh.
	static FFoliageBakerImpostorBakeResult Bake(
		UStaticMesh& SourceStaticMesh,
		UMaterialInstanceConstant& MaterialTemplate,
		const UFoliageBakerImpostorSettings& Settings,
		const FFoliageBakerProxyPreflightResult& PreflightResult);
};
