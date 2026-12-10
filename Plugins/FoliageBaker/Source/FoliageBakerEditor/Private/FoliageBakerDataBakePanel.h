#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerAssetPrecheck.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SFoliageBakerLeafUVPreview;
class SFoliageBakerTreeHierarchyPreview;
class UFoliageBakerTreeHierarchySettings;
class UObject;
class UStaticMesh;
struct FFoliageBakerTreeHierarchyPreviewData;
template <typename OptionType>
class STreeView;

// What one Data Bake step did: Analyze Hierarchy, Resolve Leaves or Bake Wind
// Data.
struct FFoliageBakerDataBakeStepResult
{
	bool bSucceeded = false;
	// The step's report, or the requirement that kept the step from running.
	FString Report;
	TArray<TStrongObjectPtr<UObject>> CreatedAssets;
};

// The Data Bake page of the Foliage Baker tool: the source mesh inputs, the
// three step buttons, the hierarchy view and the Leaf UV panel.
class SFoliageBakerDataBakePanel final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SFoliageBakerDataBakePanel)
	{
	}
		// The settings object this page edits. The editor module owns it, so
		// scripts can reach it while the tool is closed.
		SLATE_ARGUMENT(
			TStrongObjectPtr<UFoliageBakerTreeHierarchySettings>,
			Settings)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	// Makes this Static Mesh LOD the source, as picking them on the page does.
	void SetSource(UStaticMesh& StaticMesh, int32 SourceLODIndex);
	TSharedPtr<SFoliageBakerLeafUVPreview> GetLeafUVPreview() const;

	// The requirement that keeps Analyze Hierarchy disabled, or empty text.
	FText GetAnalyzeBlocker() const;
	// The requirement that keeps Resolve Leaves and Bake Wind Data disabled,
	// or empty text.
	FText GetBakeBlocker() const;

	// The three steps, as their buttons run them. Bake Wind Data runs the
	// asset pre-check on the source mesh first; AssetIssueResponse answers its
	// dialog up front, and the button leaves it unset.
	FFoliageBakerDataBakeStepResult AnalyzeTreeHierarchy();
	FFoliageBakerDataBakeStepResult ResolveDataBakeLeafOwnership();
	FFoliageBakerDataBakeStepResult BakeWindData(
		const TOptional<EFoliageBakerAssetIssueResponse>& AssetIssueResponse);

	// What the Reset Parameters button runs: Pivot Hierarchy and Voxel
	// Resolution return to their defaults. The source mesh, its LOD, the leaf
	// material section and the leaf annotations are inputs and stay.
	void ResetParameters();

private:
	bool CanAnalyzeTreeHierarchy() const;
	bool CanResolveDataBakeLeafOwnership() const;
	bool CanBakeWindData() const;
	// The line under the step buttons: what is still missing, or what to do
	// next when every step can run.
	FText GetWorkflowHint() const;
	void RefreshDataBakeSourceInput();
	// Drops the hierarchy analysis and everything shown from it. A changed
	// Voxel Resolution makes the analysis out of date.
	void ClearTreeHierarchyAnalysis();
	void HandleDataBakeLeafMaterialChanged(int32 LeafMaterialIndex);
	void RefreshDataBakeBranchOptions();
	void RefreshDataBakeBranchSelection();

	TStrongObjectPtr<UFoliageBakerTreeHierarchySettings> DataBakeSettings;
	TSharedPtr<SFoliageBakerTreeHierarchyPreview> DataBakePreview;
	TSharedPtr<SFoliageBakerLeafUVPreview> DataBakeLeafUVPreview;
	TSharedPtr<FFoliageBakerTreeHierarchyPreviewData> DataBakePreviewData;
	TArray<TSharedPtr<int32>> DataBakeBranchOptions;
	TMap<int32, TArray<TSharedPtr<int32>>> DataBakeBranchChildren;
	TSet<int32> SelectedDataBakeBranchIDs;
	TSharedPtr<STreeView<TSharedPtr<int32>>> DataBakeBranchList;
};
