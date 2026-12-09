#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "FoliageBakerSourceMeshQueue.generated.h"

class UStaticMesh;

/**
 * The Static Meshes waiting to be baked. Every Proxy Bake feature page bakes
 * the same queue, so a mesh is queued once and can be baked by any feature.
 */
UCLASS(Transient)
class FOLIAGEBAKEREDITORCOMMON_API UFoliageBakerSourceMeshQueue final : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient, EditAnywhere, Category = "Queue", meta = (DisplayName = "Static Meshes", ToolTip = "Static Mesh assets baked when Bake is clicked on any Proxy Bake feature page. Add assets here directly, use Add Selection, or right-click Static Meshes in the Content Browser."))
	TArray<TObjectPtr<UStaticMesh>> StaticMeshes;
};
