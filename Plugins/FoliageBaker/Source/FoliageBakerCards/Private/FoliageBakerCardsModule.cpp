#include "FoliageBakerCardsModule.h"

#include "Engine/StaticMesh.h"
#include "FoliageBakerCardBaker.h"
#include "FoliageBakerCardsSettings.h"
#include "FoliageBakerFeatureTool.h"
#include "Materials/MaterialInstanceConstant.h"

#define LOCTEXT_NAMESPACE "FFoliageBakerCardsModule"

namespace
{
	bool IsBillboardMode(const EFoliageBakerCardMode Mode)
	{
		return Mode == EFoliageBakerCardMode::Billboard;
	}

	bool IsMultiBillboardMode(const EFoliageBakerCardMode Mode)
	{
		return Mode == EFoliageBakerCardMode::MultiBillboard;
	}

	bool UsesTwoViewsMaterialTemplate(const UFoliageBakerCardsSettings& ToolSettings)
	{
		return IsBillboardMode(ToolSettings.Mode)
			&& ToolSettings.BillboardMode
				== EFoliageBakerBillboardMode::SinglePlaneTwoViews;
	}

	TSoftObjectPtr<UMaterialInstanceConstant> GetConfiguredMaterialTemplate(
		const UFoliageBakerCardsSettings& ToolSettings)
	{
		if (UsesTwoViewsMaterialTemplate(ToolSettings))
		{
			const UFoliageBakerBillboardSettings& BillboardModeSettings =
				*CastChecked<UFoliageBakerBillboardSettings>(
					&ToolSettings);
			return BillboardModeSettings.SinglePlaneTwoViewsMaterialInstanceTemplate;
		}
		return ToolSettings.MaterialInstanceTemplate;
	}

	FText GetSettingsBlocker(const UFoliageBakerCardsSettings& Settings)
	{
		if (!Settings.bBakeBaseColorAlphaMask
			&& !Settings.bBakeNormalMaskDepth
			&& !FFoliageBakerCardBaker::BakesPRTShadowTex(Settings))
		{
			return LOCTEXT(
				"BlockerNoTextureOutput",
				"Enable at least one texture output.");
		}
		if (IsMultiBillboardMode(Settings.Mode)
			&& !Settings.LeafMaterialKeywords.ContainsByPredicate(
				[](const FString& Keyword)
				{
					return !Keyword.TrimStartAndEnd().IsEmpty();
				}))
		{
			return LOCTEXT(
				"BlockerNoLeafMaterialKeyword",
				"Add at least one Leaf Material Keyword.");
		}
		// Single Plane - Two Views bakes with its own Parent Material Instance
		// property, so the missing one is named here instead of by the
		// controller's general check.
		if (UsesTwoViewsMaterialTemplate(Settings)
			&& !FFoliageBakerFeatureTool::HasExistingAsset(
				GetConfiguredMaterialTemplate(Settings).ToSoftObjectPath()))
		{
			return LOCTEXT(
				"BlockerNoTwoViewsMaterialTemplate",
				"Select the Single Plane - Two Views Parent Material Instance.");
		}
		return FText::GetEmpty();
	}
}

void FFoliageBakerCardsModule::ShutdownModule()
{
	BillboardSettings.Reset();
	CrossCardsSettings.Reset();
	MultiBillboardSettings.Reset();
}

void FFoliageBakerCardsModule::EnsureToolSettings(const EFoliageBakerCardMode Mode)
{
	TStrongObjectPtr<UFoliageBakerCardsSettings>& Settings = IsBillboardMode(Mode)
		? BillboardSettings
		: IsMultiBillboardMode(Mode)
			? MultiBillboardSettings
			: CrossCardsSettings;
	if (!Settings.IsValid())
	{
		if (IsBillboardMode(Mode))
		{
			FFoliageBakerFeatureTool::EnsureTransientSettings<
				UFoliageBakerCardsSettings,
				UFoliageBakerBillboardSettings>(
					Settings,
					FName(TEXT("FoliageBakerBillboardSettings")));
		}
		else if (IsMultiBillboardMode(Mode))
		{
			FFoliageBakerFeatureTool::EnsureTransientSettings<
				UFoliageBakerCardsSettings,
				UFoliageBakerMultiBillboardSettings>(
					Settings,
					FName(TEXT("FoliageBakerMultiBillboardSettings")));
		}
		else
		{
			FFoliageBakerFeatureTool::EnsureTransientSettings<
				UFoliageBakerCardsSettings,
				UFoliageBakerCrossCardsSettings>(
					Settings,
					FName(TEXT("FoliageBakerCrossCardsSettings")));
		}
	}
	Settings->Mode = Mode;
}

const TStrongObjectPtr<UFoliageBakerCardsSettings>&
	FFoliageBakerCardsModule::GetToolSettings(
		const EFoliageBakerCardMode Mode) const
{
	return IsBillboardMode(Mode)
		? BillboardSettings
		: IsMultiBillboardMode(Mode)
			? MultiBillboardSettings
			: CrossCardsSettings;
}

FFoliageBakerProxyFeature FFoliageBakerCardsModule::MakeFeature(
	const EFoliageBakerCardMode Mode,
	const TStrongObjectPtr<UFoliageBakerSourceMeshQueue>& MeshQueue)
{
	EnsureToolSettings(Mode);
	const TStrongObjectPtr<UFoliageBakerCardsSettings> Settings =
		GetToolSettings(Mode);
	check(Settings);

	FFoliageBakerProxyFeature Feature;
	Feature.DisplayName = IsBillboardMode(Mode)
		? LOCTEXT("BillboardFeatureName", "Billboard")
		: IsMultiBillboardMode(Mode)
			? LOCTEXT("MultiBillboardFeatureName", "MultiBillboard")
			: LOCTEXT("CrossCardsFeatureName", "Cross Cards");
	Feature.BakeButtonText = IsBillboardMode(Mode)
		? LOCTEXT("BakeBillboardButton", "Bake Billboard")
		: IsMultiBillboardMode(Mode)
			? LOCTEXT("BakeMultiBillboardButton", "Bake MultiBillboard")
			: LOCTEXT("BakeCrossCardsButton", "Bake Cross Cards");
	Feature.BakeButtonTooltip = IsBillboardMode(Mode)
		? LOCTEXT("BakeBillboardTooltip", "Bake the selected Single Plane - One View or Single Plane - Two Views mode for every queued Static Mesh.")
		: IsMultiBillboardMode(Mode)
			? LOCTEXT("BakeMultiBillboardTooltip", "Bake clustered leaf Billboards and, when enabled, retain and simplify the non-leaf trunk and branch geometry with its original materials.")
			: LOCTEXT("BakeCrossCardsTooltip", "Bake one Cross Cards asset for every queued Static Mesh.");
	Feature.BakeSlowTaskText = LOCTEXT("BakeCardsSlowTask", "Baking foliage cards...");
	Feature.Settings.Reset(Settings.Get());
	Feature.MeshQueue = MeshQueue;
	Feature.GetMaterialTemplate =
		[Settings]()
		{
			return GetConfiguredMaterialTemplate(*Settings);
		};
	Feature.GetSettingsBlocker =
		[Settings]()
		{
			return GetSettingsBlocker(*Settings);
		};
	Feature.BuildPreflightRequest =
		[Settings]()
		{
			return FFoliageBakerCardBaker::BuildPreflightRequest(*Settings);
		};
	Feature.BakeStaticMesh =
		[Settings](
			UStaticMesh& StaticMesh,
			UMaterialInstanceConstant& MaterialTemplate,
			const FFoliageBakerProxyPreflightResult& PreflightResult)
		{
			return FFoliageBakerFeatureTool::MakeBakeItemResult(
				FFoliageBakerCardBaker::Bake(
					StaticMesh,
					MaterialTemplate,
					*Settings,
					PreflightResult));
		};

	return Feature;
}

IMPLEMENT_MODULE(FFoliageBakerCardsModule, FoliageBakerCards)

#undef LOCTEXT_NAMESPACE
