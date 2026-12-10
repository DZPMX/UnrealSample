#include "FoliageBakerScriptLibrary.h"

#include "Engine/StaticMesh.h"
#include "FoliageBakerDataBakePanel.h"
#include "FoliageBakerEditorModule.h"
#include "FoliageBakerFeatureTool.h"
#include "FoliageBakerLeafUVPreview.h"
#include "FoliageBakerTreeHierarchySettings.h"
#include "Modules/ModuleManager.h"

namespace
{
	FFoliageBakerEditorModule& GetEditorModule()
	{
		return FModuleManager::LoadModuleChecked<FFoliageBakerEditorModule>(
			TEXT("FoliageBakerEditor"));
	}

	FFoliageBakerMeshOutputChoice MakeMeshOutputChoice(
		const FFoliageBakerScriptBakeOptions& Options)
	{
		FFoliageBakerMeshOutputChoice Choice;
		switch (Options.MeshOutput)
		{
		case EFoliageBakerScriptMeshOutput::AddToSourceMeshLODs:
			Choice.OutputMode = EFoliageBakerMeshAssetOutputMode::AddToSourceMeshLOD;
			break;
		case EFoliageBakerScriptMeshOutput::ReplaceLOD:
			Choice.OutputMode = EFoliageBakerMeshAssetOutputMode::ReplaceSourceMeshLOD;
			Choice.ReplaceLODIndex = Options.ReplaceLODIndex;
			break;
		case EFoliageBakerScriptMeshOutput::ReplaceLastLOD:
			Choice.OutputMode = EFoliageBakerMeshAssetOutputMode::ReplaceSourceMeshLOD;
			Choice.bReplaceLastLOD = true;
			break;
		case EFoliageBakerScriptMeshOutput::SeparateMeshAsset:
		default:
			Choice.OutputMode = EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset;
			break;
		}
		return Choice;
	}

	// The Leaf UV panel of the Data Bake page. Null until the tool has been
	// opened.
	TSharedPtr<SFoliageBakerLeafUVPreview> GetDataBakeLeafUVPreview()
	{
		const TSharedPtr<SFoliageBakerDataBakePanel> DataBakePanel =
			GetEditorModule().GetDataBakePanel();
		return DataBakePanel.IsValid()
			? DataBakePanel->GetLeafUVPreview()
			: nullptr;
	}

	FFoliageBakerScriptMeshResult MakeDataBakeStepScriptResult(
		const FFoliageBakerDataBakeStepResult& StepResult)
	{
		FFoliageBakerScriptMeshResult ScriptResult;
		ScriptResult.StaticMesh =
			GetEditorModule().GetDataBakeSettings().SourceStaticMesh;
		ScriptResult.bSucceeded = StepResult.bSucceeded;
		ScriptResult.Report = StepResult.Report;
		for (const TStrongObjectPtr<UObject>& CreatedAsset : StepResult.CreatedAssets)
		{
			ScriptResult.CreatedAssets.Add(CreatedAsset.Get());
		}
		return ScriptResult;
	}

	// Runs one Data Bake step on the page. Before the tool has been opened
	// there is no page, and the result says how to open it.
	FFoliageBakerScriptMeshResult RunDataBakeStep(
		const TFunctionRef<FFoliageBakerDataBakeStepResult(SFoliageBakerDataBakePanel&)> Step)
	{
		const TSharedPtr<SFoliageBakerDataBakePanel> DataBakePanel =
			GetEditorModule().GetDataBakePanel();
		FFoliageBakerDataBakeStepResult StepResult;
		if (DataBakePanel.IsValid())
		{
			StepResult = Step(*DataBakePanel);
		}
		else
		{
			StepResult.Report =
				TEXT("The Foliage Baker tool has not been opened. Set the Data Bake source first.");
		}
		return MakeDataBakeStepScriptResult(StepResult);
	}

	// Script arrays hold raw pointers at the reflection boundary; null entries
	// are left out.
	TArray<TStrongObjectPtr<UStaticMesh>> MakeStaticMeshList(
		const TArray<UStaticMesh*>& StaticMeshes)
	{
		TArray<TStrongObjectPtr<UStaticMesh>> StaticMeshList;
		StaticMeshList.Reserve(StaticMeshes.Num());
		for (const TObjectPtr<UStaticMesh> StaticMesh : StaticMeshes)
		{
			if (StaticMesh)
			{
				StaticMeshList.Emplace(StaticMesh.Get());
			}
		}
		return StaticMeshList;
	}

	TArray<FFoliageBakerScriptAssetIssue> MakeScriptAssetIssues(
		const TArray<FFoliageBakerAssetIssue>& Issues)
	{
		TArray<FFoliageBakerScriptAssetIssue> ScriptIssues;
		ScriptIssues.Reserve(Issues.Num());
		for (const FFoliageBakerAssetIssue& Issue : Issues)
		{
			FFoliageBakerScriptAssetIssue& ScriptIssue =
				ScriptIssues.AddDefaulted_GetRef();
			ScriptIssue.StaticMesh = Issue.StaticMesh.Get();
			ScriptIssue.Check = Issue.CheckId;
			ScriptIssue.Problem = Issue.Problem;
			ScriptIssue.Fix = Issue.Fix;
		}
		return ScriptIssues;
	}
}

UFoliageBakerProxyBakeSettings* UFoliageBakerScriptLibrary::GetPanelSettings(
	const EFoliageBakerProxyFeatureKind Feature)
{
	return GetEditorModule().MakeProxyFeature(Feature).Settings.Get();
}

void UFoliageBakerScriptLibrary::ResetPanelSettings(
	const EFoliageBakerProxyFeatureKind Feature)
{
	FFoliageBakerFeatureTool::ResetSettingsToDefaults(
		*GetEditorModule().MakeProxyFeature(Feature).Settings);
}

void UFoliageBakerScriptLibrary::SavePanelSettings(UObject* Settings)
{
	// A script can pass None at the reflection boundary.
	if (const TObjectPtr<UObject> SettingsObject = Settings)
	{
		FFoliageBakerFeatureTool::SaveSettings(*SettingsObject);
	}
}

bool UFoliageBakerScriptLibrary::ResetDataBakeSettings()
{
	const TSharedPtr<SFoliageBakerDataBakePanel> DataBakePanel =
		GetEditorModule().GetDataBakePanel();
	if (!DataBakePanel.IsValid())
	{
		return false;
	}
	DataBakePanel->ResetParameters();
	return true;
}

TArray<UStaticMesh*> UFoliageBakerScriptLibrary::GetQueuedStaticMeshes()
{
	TArray<UStaticMesh*> StaticMeshes;
	for (const TObjectPtr<UStaticMesh>& StaticMesh :
		GetEditorModule().GetProxyMeshQueue().StaticMeshes)
	{
		StaticMeshes.Add(StaticMesh.Get());
	}
	return StaticMeshes;
}

void UFoliageBakerScriptLibrary::SetQueuedStaticMeshes(
	const TArray<UStaticMesh*>& StaticMeshes)
{
	UFoliageBakerSourceMeshQueue& MeshQueue = GetEditorModule().GetProxyMeshQueue();
	MeshQueue.StaticMeshes.Reset(StaticMeshes.Num());
	for (const TObjectPtr<UStaticMesh> StaticMesh : StaticMeshes)
	{
		MeshQueue.StaticMeshes.Add(StaticMesh);
	}
}

FText UFoliageBakerScriptLibrary::GetBakeBlocker(
	const EFoliageBakerProxyFeatureKind Feature)
{
	return FFoliageBakerFeatureTool::GetBakeBlocker(
		GetEditorModule().MakeProxyFeature(Feature));
}

TArray<FFoliageBakerScriptAssetIssue> UFoliageBakerScriptLibrary::FindAssetIssues(
	const TArray<UStaticMesh*>& StaticMeshes)
{
	const TArray<TStrongObjectPtr<UStaticMesh>> StaticMeshList =
		MakeStaticMeshList(StaticMeshes);
	return MakeScriptAssetIssues(
		FFoliageBakerAssetPrecheck::FindIssues(StaticMeshList));
}

TArray<FFoliageBakerScriptAssetIssue> UFoliageBakerScriptLibrary::FixAssetIssues(
	const TArray<UStaticMesh*>& StaticMeshes)
{
	const TArray<TStrongObjectPtr<UStaticMesh>> StaticMeshList =
		MakeStaticMeshList(StaticMeshes);
	FFoliageBakerAssetPrecheck::FixIssues(
		FFoliageBakerAssetPrecheck::FindIssues(StaticMeshList));
	return MakeScriptAssetIssues(
		FFoliageBakerAssetPrecheck::FindIssues(StaticMeshList));
}

TArray<FFoliageBakerScriptMeshResult> UFoliageBakerScriptLibrary::BakeProxies(
	const EFoliageBakerProxyFeatureKind Feature,
	const FFoliageBakerScriptBakeOptions& Options)
{
	FFoliageBakerBatchOutputChoices OutputChoices;
	OutputChoices.MeshOutput = MakeMeshOutputChoice(Options);
	OutputChoices.ExistingAssetPolicy =
		Options.ExistingAssets == EFoliageBakerScriptExistingAssets::CreateNew
			? EFoliageBakerExistingAssetPolicy::CreateUnique
			: EFoliageBakerExistingAssetPolicy::ReuseOrCreate;

	const FFoliageBakerProxyBakeBatchResult BatchResult =
		FFoliageBakerFeatureTool::RunProxyBake(
			GetEditorModule().MakeProxyFeature(Feature),
			OutputChoices,
			EFoliageBakerAssetIssueResponse::LeaveUnfixed);

	TArray<FFoliageBakerScriptMeshResult> ScriptResults;
	ScriptResults.Reserve(BatchResult.MeshResults.Num());
	for (const FFoliageBakerProxyBakeMeshResult& MeshResult : BatchResult.MeshResults)
	{
		FFoliageBakerScriptMeshResult& ScriptResult =
			ScriptResults.AddDefaulted_GetRef();
		ScriptResult.StaticMesh = MeshResult.StaticMesh.Get();
		ScriptResult.bSucceeded = MeshResult.bSucceeded;
		ScriptResult.Report = MeshResult.Report;
		for (const TStrongObjectPtr<UObject>& CreatedAsset : MeshResult.CreatedAssets)
		{
			ScriptResult.CreatedAssets.Add(CreatedAsset.Get());
		}
	}
	return ScriptResults;
}

UFoliageBakerTreeHierarchySettings* UFoliageBakerScriptLibrary::GetDataBakeSettings()
{
	return &GetEditorModule().GetDataBakeSettings();
}

bool UFoliageBakerScriptLibrary::SetDataBakeSource(
	UStaticMesh* StaticMesh,
	const int32 SourceLODIndex)
{
	if (!StaticMesh)
	{
		return false;
	}
	GetEditorModule().OpenDataBake(*StaticMesh, SourceLODIndex);
	return true;
}

bool UFoliageBakerScriptLibrary::SelectDataBakeLeafMaterial(
	const int32 MaterialIndex)
{
	const TSharedPtr<SFoliageBakerLeafUVPreview> LeafUVPreview =
		GetDataBakeLeafUVPreview();
	return LeafUVPreview.IsValid()
		&& LeafUVPreview->SelectMaterialSection(MaterialIndex);
}

TArray<FFoliageBakerScriptLeafIsland> UFoliageBakerScriptLibrary::GetDataBakeLeafIslands()
{
	TArray<FFoliageBakerScriptLeafIsland> ScriptIslands;
	const TSharedPtr<SFoliageBakerLeafUVPreview> LeafUVPreview =
		GetDataBakeLeafUVPreview();
	if (!LeafUVPreview.IsValid())
	{
		return ScriptIslands;
	}
	const TArray<FFoliageBakerLeafUVIsland>& Islands =
		LeafUVPreview->GetUVIslands();
	ScriptIslands.Reserve(Islands.Num());
	for (int32 IslandIndex = 0; IslandIndex < Islands.Num(); ++IslandIndex)
	{
		FFoliageBakerScriptLeafIsland& ScriptIsland =
			ScriptIslands.AddDefaulted_GetRef();
		for (const FFoliageBakerLeafUVTriangle& Triangle :
			Islands[IslandIndex].Triangles)
		{
			for (const FVector2f& UV : Triangle.UVs)
			{
				ScriptIsland.TriangleUVs.Add(FVector2D(UV));
			}
		}
		const TOptional<FFoliageBakerLeafUVAnnotation> Annotation =
			LeafUVPreview->FindAnnotation(IslandIndex);
		if (Annotation.IsSet())
		{
			ScriptIsland.bHasPivot = Annotation.GetValue().bHasPivot;
			ScriptIsland.PivotUV = FVector2D(Annotation.GetValue().PivotUV);
			ScriptIsland.bHasTip = Annotation.GetValue().bHasTip;
			ScriptIsland.TipUV = FVector2D(Annotation.GetValue().TipUV);
		}
	}
	return ScriptIslands;
}

bool UFoliageBakerScriptLibrary::SetDataBakeLeafAnnotation(
	const int32 IslandIndex,
	const FVector2D PivotUV,
	const FVector2D TipUV)
{
	const TSharedPtr<SFoliageBakerLeafUVPreview> LeafUVPreview =
		GetDataBakeLeafUVPreview();
	if (!LeafUVPreview.IsValid())
	{
		return false;
	}
	LeafUVPreview->SelectIsland(IslandIndex, false);
	const int32 PivotIslandCount = LeafUVPreview->StoreLeafPointOnSelection(
		EFoliageBakerLeafUVPoint::Pivot,
		FVector2f(PivotUV));
	const int32 TipIslandCount = LeafUVPreview->StoreLeafPointOnSelection(
		EFoliageBakerLeafUVPoint::Tip,
		FVector2f(TipUV));
	return PivotIslandCount == 1 && TipIslandCount == 1;
}

void UFoliageBakerScriptLibrary::ClearDataBakeLeafAnnotation(
	const int32 IslandIndex)
{
	const TSharedPtr<SFoliageBakerLeafUVPreview> LeafUVPreview =
		GetDataBakeLeafUVPreview();
	if (LeafUVPreview.IsValid())
	{
		LeafUVPreview->SelectIsland(IslandIndex, false);
		LeafUVPreview->ClearSelectedAnnotation();
	}
}

FFoliageBakerScriptMeshResult UFoliageBakerScriptLibrary::AnalyzeDataBakeHierarchy()
{
	return RunDataBakeStep(
		[](SFoliageBakerDataBakePanel& DataBakePanel)
		{
			return DataBakePanel.AnalyzeTreeHierarchy();
		});
}

FFoliageBakerScriptMeshResult UFoliageBakerScriptLibrary::ResolveDataBakeLeaves()
{
	return RunDataBakeStep(
		[](SFoliageBakerDataBakePanel& DataBakePanel)
		{
			return DataBakePanel.ResolveDataBakeLeafOwnership();
		});
}

FFoliageBakerScriptMeshResult UFoliageBakerScriptLibrary::BakeWindData()
{
	return RunDataBakeStep(
		[](SFoliageBakerDataBakePanel& DataBakePanel)
		{
			return DataBakePanel.BakeWindData(
				EFoliageBakerAssetIssueResponse::LeaveUnfixed);
		});
}
