#include "FoliageBakerBillboardCloudsModule.h"

#include "FoliageBakerBillboardCloudsBaker.h"
#include "FoliageBakerBillboardCloudsSettings.h"
#include "FoliageBakerFeatureTool.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceConstant.h"

#define LOCTEXT_NAMESPACE "FFoliageBakerBillboardCloudsModule"

void FFoliageBakerBillboardCloudsModule::ShutdownModule()
{
	ToolSettings.Reset();
}

void FFoliageBakerBillboardCloudsModule::EnsureToolSettings()
{
	if (!ToolSettings.IsValid())
	{
		FFoliageBakerFeatureTool::EnsureTransientSettings(
			ToolSettings,
			FName(TEXT("FoliageBakerBillboardCloudsSettings")));
	}
}

FFoliageBakerProxyFeature FFoliageBakerBillboardCloudsModule::MakeFeature(
	const TStrongObjectPtr<UFoliageBakerSourceMeshQueue>& MeshQueue)
{
	EnsureToolSettings();
	const TStrongObjectPtr<UFoliageBakerBillboardCloudsSettings> Settings = ToolSettings;

	FFoliageBakerProxyFeature Feature;
	Feature.DisplayName =
		LOCTEXT("BillboardCloudsFeatureName", "BillboardClouds");
	Feature.BakeButtonText =
		LOCTEXT("UnifiedBakeBillboardCloudsButton", "Bake BillboardClouds");
	Feature.BakeButtonTooltip = LOCTEXT(
		"UnifiedBakeBillboardCloudsTooltip",
		"Bake BillboardClouds assets for every queued Static Mesh.");
	Feature.BakeSlowTaskText = LOCTEXT(
		"CreatePlaneProxyMeshesSlowTask",
		"Creating Billboard Clouds plane proxy meshes...");
	Feature.bShowDetailsOptions = false;
	Feature.bShowPropertyMatrixButton = false;
	Feature.Settings.Reset(Settings.Get());
	Feature.MeshQueue = MeshQueue;
	Feature.GetMaterialTemplate =
		[Settings]()
		{
			return Settings->MaterialInstanceTemplate;
		};
	Feature.GetSettingsBlocker =
		[Settings]()
		{
			return FFoliageBakerBillboardCloudsBaker::HasAnyAtlasOutput(*Settings)
				? FText::GetEmpty()
				: LOCTEXT(
					"BlockerNoTextureOutput",
					"Enable at least one texture output.");
		};
	Feature.BuildPreflightRequest =
		[Settings]()
		{
			return FFoliageBakerBillboardCloudsBaker::BuildPreflightRequest(*Settings);
		};
	Feature.BakeStaticMesh =
		[Settings](
			UStaticMesh& StaticMesh,
			UMaterialInstanceConstant& MaterialTemplate,
			const FFoliageBakerProxyPreflightResult& PreflightResult)
		{
			return FFoliageBakerFeatureTool::MakeBakeItemResult(
				FFoliageBakerBillboardCloudsBaker::Bake(
					StaticMesh,
					MaterialTemplate,
					*Settings,
					PreflightResult));
		};

	return Feature;
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FFoliageBakerBillboardCloudsModule, FoliageBakerBillboardClouds)
