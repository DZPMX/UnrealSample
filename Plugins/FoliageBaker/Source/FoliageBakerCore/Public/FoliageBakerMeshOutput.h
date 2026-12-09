#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectPtr.h"

class UMaterialInterface;

enum class EFoliageBakerMeshAssetOutputMode : uint8
{
	SeparateMeshAsset,
	AddToSourceMeshLOD,
	ReplaceSourceMeshLOD
};

namespace UE::FoliageBaker
{
	// Wording bake reports use for where the generated proxy mesh was written.
	inline const TCHAR* GetMeshOutputModeText(
		const EFoliageBakerMeshAssetOutputMode OutputMode)
	{
		switch (OutputMode)
		{
		case EFoliageBakerMeshAssetOutputMode::AddToSourceMeshLOD:
			return TEXT("added to source mesh LODs");
		case EFoliageBakerMeshAssetOutputMode::ReplaceSourceMeshLOD:
			return TEXT("replaced source mesh LOD");
		case EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset:
		default:
			return TEXT("separate mesh asset");
		}
	}
}

struct FOLIAGEBAKERCORE_API FFoliageBakerMeshOutputSelection
{
	EFoliageBakerMeshAssetOutputMode OutputMode =
		EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset;
	int32 ReplaceLODIndex = INDEX_NONE;
};

struct FOLIAGEBAKERCORE_API FFoliageBakerMeshMaterialSlot
{
	FName MaterialSlotName = NAME_None;
	TObjectPtr<UMaterialInterface> Material;
};
