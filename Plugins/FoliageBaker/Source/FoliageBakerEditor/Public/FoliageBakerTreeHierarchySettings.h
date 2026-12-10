#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "FoliageBakerTreeHierarchySettings.generated.h"

class UStaticMesh;

UENUM(BlueprintType)
enum class EFoliageBakerPivotHierarchy : uint8
{
	ThreeLevels UMETA(DisplayName = "3 Levels (Trunk / Branch / Leaf)"),
	FourLevels UMETA(DisplayName = "4 Levels (Trunk / Branch / Subbranch / Leaf)")
};

// PerObjectConfig: the Data Bake panel's settings object loads and saves its own
// config section. The class default object keeps the defaults, which is what
// the panel's Reset restores.
UCLASS(BlueprintType, config = EditorPerProjectUserSettings, PerObjectConfig, Transient, PrioritizeCategories = ("Hierarchy", "Mesh"), meta = (DisplayName = "Foliage Baker - Data Bake"))
class FOLIAGEBAKEREDITOR_API UFoliageBakerTreeHierarchySettings final : public UObject
{
	GENERATED_BODY()

public:
	// Undo and redo change the values without going through the panel, so the
	// restored values are saved here.
	virtual void PostEditUndo() override;

	UPROPERTY(config, EditAnywhere, Category = "Hierarchy", meta = (DisplayName = "Pivot Hierarchy", ToolTip = "Whether Analyze Hierarchy keeps all non-trunk wood in one Branch level, or adds one Subbranch level before the leaves. Applied the next time Analyze Hierarchy runs."))
	EFoliageBakerPivotHierarchy PivotHierarchy =
		EFoliageBakerPivotHierarchy::ThreeLevels;

	UPROPERTY(Transient, EditAnywhere, Category = "Mesh", meta = (DisplayName = "Source Static Mesh", ToolTip = "The single Static Mesh whose selected source LOD is analyzed and edited in Data Bake."))
	TObjectPtr<UStaticMesh> SourceStaticMesh;

	UPROPERTY(Transient, EditAnywhere, Category = "Mesh", meta = (ClampMin = "0", ClampMax = "7", DisplayName = "Source LOD Index", ToolTip = "Source Static Mesh LOD used for hierarchy analysis and UV0 leaf ownership resolution."))
	int32 SourceLODIndex = 0;

	UPROPERTY(Transient, EditAnywhere, Category = "Mesh", meta = (ClampMin = "800", ClampMax = "1000", DisplayName = "Voxel Resolution", ToolTip = "Cells along the longest wood bounds dimension. Used by solidification and GPU skeletonization. Higher values increase detail and memory use."))
	int32 VoxelResolution = 800;
};
