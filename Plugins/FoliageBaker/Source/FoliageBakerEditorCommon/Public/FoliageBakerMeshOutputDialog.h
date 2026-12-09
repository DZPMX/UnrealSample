#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerAssetBuilder.h"
#include "FoliageBakerMeshOutput.h"

class UStaticMesh;

struct FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerExistingAssetDecision
{
	EFoliageBakerExistingAssetPolicy ExistingAssetPolicy =
		EFoliageBakerExistingAssetPolicy::CreateOnly;
	int32 AssetNameVersion = 0;
};

/**
 * Where the generated proxy mesh is written, as picked in the Mesh Output
 * dialog. It is not tied to one mesh, so a bake batch can reuse it for every
 * remaining mesh; ResolveForMesh turns it into that mesh's concrete target.
 */
struct FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerMeshOutputChoice
{
	EFoliageBakerMeshAssetOutputMode OutputMode =
		EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset;
	// LOD replaced by ReplaceSourceMeshLOD when bReplaceLastLOD is false.
	int32 ReplaceLODIndex = INDEX_NONE;
	// ReplaceSourceMeshLOD replaces each mesh's own last LOD.
	bool bReplaceLastLOD = false;

	FFoliageBakerMeshOutputSelection ResolveForMesh(
		const UStaticMesh& SourceStaticMesh) const;
};

/**
 * Dialog answers the user asked to reuse for every remaining mesh of one bake
 * batch. An unset member means the next mesh that needs that answer opens its
 * dialog.
 */
struct FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerBatchOutputChoices
{
	TOptional<FFoliageBakerMeshOutputChoice> MeshOutput;
	TOptional<EFoliageBakerExistingAssetPolicy> ExistingAssetPolicy;
};

class FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerMeshOutputDialog final
{
public:
	// Uses the stored batch choice when there is one; otherwise opens the dialog
	// for this mesh. RemainingMeshCount is the number of queued meshes after
	// this one: when it is positive the dialog offers to store the answer for
	// them. Cancel returns an unset optional.
	static TOptional<FFoliageBakerMeshOutputSelection> SelectForMesh(
		const UStaticMesh& SourceStaticMesh,
		int32 SourceLODIndex,
		int32 RemainingMeshCount,
		TOptional<FFoliageBakerMeshOutputChoice>& InOutBatchChoice);
};

class FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerExistingAssetDialog final
{
public:
	// Returns CreateOnly without opening a window when none of the requested
	// object paths exists. Otherwise uses the stored batch policy when there is
	// one, or opens the dialog, which offers to store the answer when
	// RemainingMeshCount is positive. Cancel returns an unset optional with an
	// empty error.
	static TOptional<FFoliageBakerExistingAssetDecision> OpenIfNeeded(
		const TArray<FFoliageBakerGeneratedAssetPath>& GeneratedAssets,
		int32 RemainingMeshCount,
		TOptional<EFoliageBakerExistingAssetPolicy>& InOutBatchPolicy,
		FString& OutError);
};
