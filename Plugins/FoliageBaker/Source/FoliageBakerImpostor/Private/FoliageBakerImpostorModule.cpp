#include "FoliageBakerImpostorModule.h"

#include "Engine/StaticMesh.h"
#include "FoliageBakerFeatureTool.h"
#include "FoliageBakerImpostorBaker.h"
#include "FoliageBakerImpostorSettings.h"
#include "Materials/MaterialInstanceConstant.h"

#define LOCTEXT_NAMESPACE "FFoliageBakerImpostorModule"

void FFoliageBakerImpostorModule::ShutdownModule()
{
	ToolSettings.Reset();
}

void FFoliageBakerImpostorModule::EnsureToolSettings()
{
	if (!ToolSettings.IsValid())
	{
		FFoliageBakerFeatureTool::EnsureTransientSettings(
			ToolSettings,
			FName(TEXT("FoliageBakerImpostorSettings")));
	}
}

FFoliageBakerProxyFeature FFoliageBakerImpostorModule::MakeFeature(
	const TStrongObjectPtr<UFoliageBakerSourceMeshQueue>& MeshQueue)
{
	EnsureToolSettings();
	const TStrongObjectPtr<UFoliageBakerImpostorSettings> Settings = ToolSettings;

	FFoliageBakerProxyFeature Feature;
	Feature.DisplayName = LOCTEXT("ImpostorFeatureName", "Impostor");
	Feature.BakeButtonText = LOCTEXT("BakeImpostorButton", "Bake Impostor");
	Feature.BakeButtonTooltip =
		LOCTEXT("BakeImpostorTooltip", "Bake one Impostor asset for every queued Static Mesh.");
	Feature.BakeSlowTaskText =
		LOCTEXT("BakeImpostorSlowTask", "Baking foliage Impostors...");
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
			return Settings->bBakeBaseColorAlphaMask
				|| Settings->bBakeNormalMaskDepth
				|| Settings->bBakePRTShadowTex
				? FText::GetEmpty()
				: LOCTEXT(
					"BlockerNoTextureOutput",
					"Enable at least one texture output.");
		};
	Feature.BuildPreflightRequest =
		[Settings]()
		{
			return FFoliageBakerImpostorBaker::BuildPreflightRequest(*Settings);
		};
	Feature.BakeStaticMesh =
		[Settings](
			UStaticMesh& StaticMesh,
			UMaterialInstanceConstant& MaterialTemplate,
			const FFoliageBakerProxyPreflightResult& PreflightResult)
		{
			return FFoliageBakerFeatureTool::MakeBakeItemResult(
				FFoliageBakerImpostorBaker::Bake(
					StaticMesh,
					MaterialTemplate,
					*Settings,
					PreflightResult));
		};

	return Feature;
}

IMPLEMENT_MODULE(FFoliageBakerImpostorModule, FoliageBakerImpostor)

#undef LOCTEXT_NAMESPACE
