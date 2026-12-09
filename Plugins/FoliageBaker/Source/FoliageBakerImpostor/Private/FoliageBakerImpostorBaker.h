#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerMeshOutput.h"
#include "UObject/StrongObjectPtr.h"

class UMaterialInstanceConstant;
class UStaticMesh;
class UTexture2D;
class UFoliageBakerImpostorSettings;
struct FFoliageBakerProxyPreflightRequest;
struct FFoliageBakerProxyPreflightResult;

struct FFoliageBakerImpostorBakeResult
{
	bool bSucceeded = false;
	TStrongObjectPtr<UStaticMesh> ProxyMesh;
	int32 SourceMeshLODIndex = INDEX_NONE;
	TStrongObjectPtr<UTexture2D> BaseColorAlphaMaskTexture;
	TStrongObjectPtr<UTexture2D> NormalMaskDepthTexture;
	TStrongObjectPtr<UTexture2D> PRTShadowTexture;
	TStrongObjectPtr<UMaterialInstanceConstant> MaterialInstance;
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
