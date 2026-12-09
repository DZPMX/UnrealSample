#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerCardsSettings.h"
#include "FoliageBakerMaskedMaterialBaker.h"
#include "FoliageBakerMeshOutput.h"
#include "UObject/StrongObjectPtr.h"

class UMaterialInstanceConstant;
class UStaticMesh;
class UTexture2D;
struct FFoliageBakerProxyPreflightRequest;
struct FFoliageBakerProxyPreflightResult;

struct FFoliageBakerCardBakeResult
{
	bool bSucceeded = false;
	TStrongObjectPtr<UStaticMesh> ProxyMesh;
	int32 SourceMeshLODIndex = INDEX_NONE;
	TStrongObjectPtr<UTexture2D> ColorAlphaMaskTexture;
	TStrongObjectPtr<UTexture2D> NormalMaskDepthTexture;
	TStrongObjectPtr<UMaterialInstanceConstant> MaterialInstance;
	TArray<TStrongObjectPtr<UObject>> CreatedAssets;
	FString Report;
};


class FFoliageBakerCardBaker final
{
public:
	// Whether these settings bake a PRTShadowTex atlas.
	static bool BakesPRTShadowTex(const UFoliageBakerCardsSettings& Settings);

	// The output plan a bake of Settings needs settled before it starts.
	static FFoliageBakerProxyPreflightRequest BuildPreflightRequest(
		const UFoliageBakerCardsSettings& Settings);

	// PreflightResult is the settled output plan for SourceStaticMesh.
	static FFoliageBakerCardBakeResult Bake(
		UStaticMesh& SourceStaticMesh,
		UMaterialInstanceConstant& MaterialTemplate,
		const UFoliageBakerCardsSettings& Settings,
		const FFoliageBakerProxyPreflightResult& PreflightResult);
};
