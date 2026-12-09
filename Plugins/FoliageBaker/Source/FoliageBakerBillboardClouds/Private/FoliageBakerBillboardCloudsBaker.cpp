#include "FoliageBakerBillboardCloudsBaker.h"

#include "FoliageBakerBillboardCloudsSettings.h"
#include "FoliageBakerAssetBuilder.h"
#include "FoliageBakerBakeReport.h"
#include "FoliageBakerAtlasTools.h"
#include "FoliageBakerMaterialResolver.h"
#include "FoliageBakerKMeansPlaneCover.h"
#include "FoliageBakerPlaneCover.h"
#include "FoliageBakerProjectedAtlasBake.h"
#include "FoliageBakerProxyGeometry.h"
#include "FoliageBakerProxyAssets.h"
#include "FoliageBakerProxyPreflight.h"
#include "FoliageBakerSourceMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceConstant.h"
#include "MeshDescription.h"
#include "Modules/ModuleManager.h"
#include "StaticMeshResources.h"

DEFINE_LOG_CATEGORY_STATIC(LogFoliageBakerBillboardClouds, Log, All);

namespace
{
	UE::FoliageBaker::PlaneCover::FPlaneProxySettings BuildSettingsForMesh(const FBoxSphereBounds& SourceLODBounds, const UFoliageBakerBillboardCloudsSettings& EditorSettings)
	{
		UE::FoliageBaker::PlaneCover::FPlaneProxySettings Settings;
		switch (EditorSettings.KMeansCrackReductionMode)
		{
		case EBillboardCloudsCrackReductionMode::ScaledEnvelopeClip:
			Settings.CrackReductionMode = UE::FoliageBaker::PlaneCover::EPlaneProxyCrackReductionMode::ScaledEnvelopeClip;
			break;
		case EBillboardCloudsCrackReductionMode::Off:
		default:
			Settings.CrackReductionMode = UE::FoliageBaker::PlaneCover::EPlaneProxyCrackReductionMode::Off;
			break;
		}
		Settings.CrackReductionProjectionScale = FMath::Clamp(EditorSettings.KMeansCrackReductionProjectionScale, 0.0, 1.0);
		Settings.TextureResolutionMode = EditorSettings.TextureResolutionMode;
		Settings.TargetTexelsPerMeter =
			FMath::Max(EditorSettings.TargetTexelsPerMeter, 0.01);
		Settings.MinimumTextureAtlasResolution =
			FMath::Clamp(
				EditorSettings.MinimumTextureAtlasResolution,
				UE::FoliageBaker::TextureResolution::MinimumSupportedAtlasResolution,
				UE::FoliageBaker::TextureResolution::MaximumSupportedAtlasResolution);
		Settings.TextureAtlasResolution = FMath::Clamp(
			EditorSettings.TextureAtlasResolution,
			UE::FoliageBaker::TextureResolution::MinimumSupportedAtlasResolution,
			UE::FoliageBaker::TextureResolution::MaximumSupportedAtlasResolution);
		Settings.AtlasVConvention = UE::FoliageBaker::PlaneCover::EAtlasVConvention::GeometryMinVToTextureMinV;
		switch (EditorSettings.DoubleSidedBakeMode)
		{
		case EBillboardCloudsDoubleSidedBakeMode::TrunkCardsOnly:
			Settings.DoubleSidedBakeMode = UE::FoliageBaker::PlaneCover::EDoubleSidedBakeMode::TrunkCardsOnly;
			break;
		case EBillboardCloudsDoubleSidedBakeMode::BillboardPlanesOnly:
			Settings.DoubleSidedBakeMode = UE::FoliageBaker::PlaneCover::EDoubleSidedBakeMode::BillboardPlanesOnly;
			break;
		case EBillboardCloudsDoubleSidedBakeMode::AllPlanes:
			Settings.DoubleSidedBakeMode = UE::FoliageBaker::PlaneCover::EDoubleSidedBakeMode::AllPlanes;
			break;
		case EBillboardCloudsDoubleSidedBakeMode::Off:
		default:
			Settings.DoubleSidedBakeMode = UE::FoliageBaker::PlaneCover::EDoubleSidedBakeMode::Off;
			break;
		}
		Settings.ErrorTolerance = FMath::Max(
			FMath::Max(0.0, EditorSettings.MinimumErrorCm),
			SourceLODBounds.SphereRadius * FMath::Max(0.0, EditorSettings.RelativeError));
		switch (EditorSettings.TrunkCardAtlasScale)
		{
		case EBillboardCloudsTrunkCardAtlasScale::HalfX:
			Settings.TrunkCardAtlasScale = 0.5;
			break;
		case EBillboardCloudsTrunkCardAtlasScale::OneX:
			Settings.TrunkCardAtlasScale = 1.0;
			break;
		case EBillboardCloudsTrunkCardAtlasScale::OnePointFiveX:
			Settings.TrunkCardAtlasScale = 1.5;
			break;
		case EBillboardCloudsTrunkCardAtlasScale::TwoX:
			Settings.TrunkCardAtlasScale = 2.0;
			break;
		default:
			Settings.TrunkCardAtlasScale = 1.0;
			break;
		}
		Settings.bEnableAlphaAwareTileCrop = EditorSettings.bEnableAlphaAwareTileCrop;
		Settings.AlphaAwareTileCropGuardPixels = FMath::Clamp(EditorSettings.AlphaAwareTileCropGuardPixels, 2, 16);
		return Settings;
	}

	UE::FoliageBaker::BillboardClouds::FKMeansPlaneCoverSettings BuildKMeansSettings(
		const UFoliageBakerBillboardCloudsSettings& EditorSettings)
	{
		UE::FoliageBaker::BillboardClouds::FKMeansPlaneCoverSettings Settings;
		Settings.PlaneCount = FMath::Clamp(EditorSettings.KMeansPlaneCount, 1, 512);
		Settings.MaxIterations = FMath::Clamp(EditorSettings.KMeansMaxIterations, 1, 512);
		return Settings;
	}

	struct FTrunkCardTriangleSplit
	{
		bool bEnabled = false;
		int32 MatchedMaterialCount = 0;
		TArray<UE::FoliageBaker::PlaneCover::FSourceTriangle> BillboardTriangles;
		TArray<int32> BillboardToSourceTriangleIndices;
		TArray<int32> TrunkTriangleIndices;
	};

	FTrunkCardTriangleSplit SplitTrianglesForTrunkCards(
		const UStaticMesh& StaticMesh,
		TArray<UE::FoliageBaker::PlaneCover::FSourceTriangle>& SourceTriangles,
		const bool bEnableTrunkCards,
		const TArray<FString>& RawKeywords)
	{
		FTrunkCardTriangleSplit Split;
		const UE::FoliageBaker::MaterialResolver::FMaterialKeywordMatchResult MaterialMatches =
			UE::FoliageBaker::MaterialResolver::ResolveMaterialKeywordMatches(
				StaticMesh,
				RawKeywords);
		Split.bEnabled = bEnableTrunkCards && MaterialMatches.bEnabled;
		Split.MatchedMaterialCount = MaterialMatches.MatchedMaterialCount;
		Split.BillboardTriangles.Reserve(SourceTriangles.Num());
		Split.BillboardToSourceTriangleIndices.Reserve(SourceTriangles.Num());

		for (int32 SourceTriangleIndex = 0; SourceTriangleIndex < SourceTriangles.Num(); ++SourceTriangleIndex)
		{
			UE::FoliageBaker::PlaneCover::FSourceTriangle& Triangle = SourceTriangles[SourceTriangleIndex];
			Triangle.bIsTrunk = MaterialMatches.IsMatch(Triangle.MaterialIndex);
			const bool bUseTrunkCards = Split.bEnabled && Triangle.bIsTrunk;
			Triangle.bTrunkCardOnly = bUseTrunkCards;
			if (bUseTrunkCards)
			{
				Split.TrunkTriangleIndices.Add(SourceTriangleIndex);
			}
			else
			{
				Split.BillboardToSourceTriangleIndices.Add(SourceTriangleIndex);
				Split.BillboardTriangles.Add(Triangle);
			}
		}

		return Split;
	}

	UE::FoliageBaker::PlaneCover::FPlaneProxySet RemapPlaneCoverResultToSourceTriangles(
		const UE::FoliageBaker::PlaneCover::FPlaneProxySet& BillboardResult,
		const TArray<int32>& BillboardToSourceTriangleIndices,
		const int32 SourceTriangleCount)
	{
		UE::FoliageBaker::PlaneCover::FPlaneProxySet RemappedResult = BillboardResult;
		RemappedResult.SourceTriangleCount = SourceTriangleCount;
		for (UE::FoliageBaker::PlaneCover::FPlaneProxyInput& Plane : RemappedResult.Planes)
		{
			TArray<int32> RemappedTriangleIndices;
			RemappedTriangleIndices.Reserve(Plane.TriangleIndices.Num());
			for (const int32 BillboardTriangleIndex : Plane.TriangleIndices)
			{
				if (BillboardToSourceTriangleIndices.IsValidIndex(BillboardTriangleIndex))
				{
					RemappedTriangleIndices.Add(BillboardToSourceTriangleIndices[BillboardTriangleIndex]);
				}
			}
			Plane.TriangleIndices = MoveTemp(RemappedTriangleIndices);
		}
		return RemappedResult;
	}

	int32 AppendTrunkCrossCardPlanes(
		const TArray<UE::FoliageBaker::PlaneCover::FSourceTriangle>& SourceTriangles,
		const TArray<int32>& TrunkTriangleIndices,
		const int32 RequestedTrunkPlaneCount,
		UE::FoliageBaker::PlaneCover::FPlaneProxySet& InOutResult)
	{
		if (TrunkTriangleIndices.IsEmpty())
		{
			return 0;
		}

		FBox TrunkBounds(ForceInit);
		double TrunkArea = 0.0;
		for (const int32 TriangleIndex : TrunkTriangleIndices)
		{
			if (!SourceTriangles.IsValidIndex(TriangleIndex))
			{
				continue;
			}

			const UE::FoliageBaker::PlaneCover::FSourceTriangle& Triangle = SourceTriangles[TriangleIndex];
			TrunkArea += Triangle.Area;
			for (const FVector& Vertex : Triangle.Vertices)
			{
				TrunkBounds += Vertex;
			}
		}

		if (!TrunkBounds.IsValid)
		{
			return 0;
		}

		const int32 TrunkPlaneCount = FMath::Clamp(RequestedTrunkPlaneCount, 2, 8);
		for (int32 PlaneIndex = 0; PlaneIndex < TrunkPlaneCount; ++PlaneIndex)
		{
			const double AngleRadians = static_cast<double>(PlaneIndex) * UE_DOUBLE_PI / static_cast<double>(TrunkPlaneCount);
			const FVector Normal(FMath::Cos(AngleRadians), FMath::Sin(AngleRadians), 0.0);
			const FVector AxisV = FVector::UpVector;
			FVector AxisU = FVector::CrossProduct(AxisV, Normal).GetSafeNormal();
			if (AxisU.IsNearlyZero())
			{
				AxisU = FVector::RightVector;
			}

			UE::FoliageBaker::PlaneCover::FPlaneProxyInput& Plane = InOutResult.Planes.AddDefaulted_GetRef();
			Plane.Normal = Normal;
			Plane.Rho = 0.0;
			Plane.Score = TrunkArea;
			Plane.CoveredArea = TrunkArea;
			Plane.TriangleIndices = TrunkTriangleIndices;
			Plane.bIsTrunkCard = true;
			Plane.bUseFixedPlaneFrame = true;
			Plane.FixedAxisU = AxisU;
			Plane.FixedAxisV = AxisV;
		}

		InOutResult.CoveredTriangleCount += TrunkTriangleIndices.Num();
		InOutResult.CoveredArea += TrunkArea;
		return TrunkPlaneCount;
	}

	FString BuildTrunkCrossCardSummary(const FTrunkCardTriangleSplit& Split, const int32 TrunkPlaneCount, const double TrunkCardAtlasScale)
	{
		if (!Split.bEnabled)
		{
			return TEXT("");
		}

		FString LayoutName = TEXT("off");
		if (TrunkPlaneCount == 2)
		{
			LayoutName = TEXT("cross card");
		}
		else if (TrunkPlaneCount == 3)
		{
			LayoutName = TEXT("three-way star");
		}
		else if (TrunkPlaneCount == 4)
		{
			LayoutName = TEXT("four-way star");
		}
		else if (TrunkPlaneCount > 4)
		{
			LayoutName = FString::Printf(TEXT("%d-way star"), TrunkPlaneCount);
		}

		return FString::Printf(
			TEXT("\n  trunk cards: enabled, matched materials=%d, trunk triangles=%d, billboard input triangles=%d, vertical planes=%d (%s), atlas scale=%.1fx, origin-centered, shooting=horizontal ortho trunk-only"),
			Split.MatchedMaterialCount,
			Split.TrunkTriangleIndices.Num(),
			Split.BillboardTriangles.Num(),
			TrunkPlaneCount,
			*LayoutName,
			FMath::Clamp(TrunkCardAtlasScale, 0.5, 2.0));
	}

	using FAtlasOutputSelection = UE::FoliageBaker::MaterialResolver::FMaterialOutputSelection;

	using FAtlasBakeStats = UE::FoliageBaker::ProjectedAtlasBake::FStats;

	UE::FoliageBaker::ProjectedAtlasBake::FPolicy BuildBillboardAtlasPolicy(
		const FAtlasOutputSelection& OutputSelection)
	{
		UE::FoliageBaker::ProjectedAtlasBake::FPolicy Policy;
		Policy.OutputSelection = OutputSelection;
		Policy.InvalidMaterialPolicy =
			UE::FoliageBaker::ProjectedAtlasBake::EInvalidMaterialPolicy::UseDefaultMaterial;
		Policy.bIncludeCrackReductionForTrunkCards = false;
		Policy.DiagnosticName = TEXT("BillboardClouds atlas");
		Policy.MaterialAlphaPolicyDetails =
			TEXT(" source masked-shader coverage controls one shared per-tile RDG depth competition; the winning fragment supplies BaseColor, object normal, source triangle ID, and shared-range depth; no CPU material-property fallback");
		return Policy;
	}

	bool BakeBillboardAtlasGPU(
		const UStaticMesh& SourceStaticMesh,
		const FBoxSphereBounds& SourceLODBounds,
		const FBoxSphereBounds& FixedFrameWPOBounds,
		const TArray<UE::FoliageBaker::PlaneCover::FSourceTriangle>& Triangles,
		const FFoliageBakerBakeMaterialOverrideSet& BakeMaterialOverrides,
		const TArray<UE::FoliageBaker::PlaneCover::FPlaneProxyPlaneInfo>& PlaneInfos,
		const UE::FoliageBaker::PlaneCover::FPlaneProxyMeshStats& ProxyStats,
		const UE::FoliageBaker::PlaneCover::FPlaneProxySettings& Settings,
		const FAtlasOutputSelection& OutputSelection,
		TArray<FColor>& OutPixels,
		TArray<FColor>& OutNormalPixels,
		FAtlasBakeStats& OutStats,
		FString& OutError)
	{
		const UE::FoliageBaker::ProjectedAtlasBake::FInputs Inputs(
			SourceStaticMesh,
			SourceLODBounds,
			FixedFrameWPOBounds,
			Triangles,
			BakeMaterialOverrides,
			PlaneInfos,
			ProxyStats,
			Settings);
		const UE::FoliageBaker::ProjectedAtlasBake::FPolicy Policy =
			BuildBillboardAtlasPolicy(OutputSelection);

		UE::FoliageBaker::ProjectedAtlasBake::FResult Result;
		if (!UE::FoliageBaker::ProjectedAtlasBake::Bake(
				Inputs,
				Policy,
				Result,
				OutError))
		{
			return false;
		}

		OutPixels = MoveTemp(Result.ColorAtlasPixels);
		OutNormalPixels = MoveTemp(Result.NormalPixels);
		OutStats = MoveTemp(Result.Stats);
		return true;
	}

	FFoliageBakerSourceLODAssetParams BuildSourceLODAssetParams(
		const UFoliageBakerBillboardCloudsSettings& Settings)
	{
		FFoliageBakerSourceLODAssetParams Params;
		Params.SourceLODIndex = Settings.SourceLODIndex;
		Params.DesiredUVChannelCount = 3;

		Params.RebuildLODMetadataKey = FName(TEXT("FoliageBaker.BillboardCloudsLOD"));
		return Params;
	}

	struct FProxyPlaneCoverBuildData : FFoliageBakerSourceMeshData
	{
		UE::FoliageBaker::PlaneCover::FPlaneProxySettings Settings;
		UE::FoliageBaker::BillboardClouds::FKMeansPlaneCoverSettings KMeansSettings;
		FTrunkCardTriangleSplit TrunkSplit;
		UE::FoliageBaker::BillboardClouds::FKMeansPlaneCoverResult BillboardResult;
		UE::FoliageBaker::PlaneCover::FPlaneProxySet ProxyResult;
		bool bHasBillboardResult = false;
		int32 TrunkPlaneCount = 0;
	};

	using FProxyMeshBuildData = FFoliageBakerProxyGeometry;

	struct FProxyTextureBuildData
	{
		FAtlasOutputSelection OutputSelection;
		TArray<FColor> AtlasPixels;
		TArray<FColor> NormalAtlasPixels;
		FAtlasBakeStats AtlasStats;
		TStrongObjectPtr<UTexture2D> AtlasTexture;
		TStrongObjectPtr<UTexture2D> NormalAtlasTexture;
		TStrongObjectPtr<UMaterialInstanceConstant> Material;
	};

	struct FProxyAssetBuildResult
	{
		bool bSucceeded = false;
		FString Report;
		TStrongObjectPtr<UStaticMesh> ProxyMesh;
		EFoliageBakerMeshAssetOutputMode MeshOutputMode = EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset;
		int32 SourceMeshLODIndex = INDEX_NONE;
		TStrongObjectPtr<UTexture2D> AtlasTexture;
		TStrongObjectPtr<UTexture2D> NormalAtlasTexture;
		TStrongObjectPtr<UMaterialInstanceConstant> Material;
	};

	FProxyAssetBuildResult MakeProxyBuildFailure(const UStaticMesh& StaticMesh, const FString& Error)
	{
		FProxyAssetBuildResult Result;
		const FString MeshName = StaticMesh.GetName();
		Result.Report = FFoliageBakerBakeReport::MakeFailure(MeshName, Error);
		UE_LOG(LogFoliageBakerBillboardClouds, Warning, TEXT("%s"), *Result.Report);
		return Result;
	}

	FString BuildBillboardCloudsOrTrunkSummary(
		const UStaticMesh& StaticMesh,
		const FProxyPlaneCoverBuildData& CoverData)
	{
		FString Summary;
		if (CoverData.bHasBillboardResult)
		{
			Summary = UE::FoliageBaker::BillboardClouds::SummarizeKMeansPlaneCover(
				StaticMesh.GetName(),
				CoverData.KMeansSettings,
				CoverData.Settings,
				CoverData.BillboardResult);
		}
		else
		{
			Summary = FString::Printf(
				TEXT("%s\n  algorithm: Billboard Clouds skipped; all matched triangles are routed to fixed trunk cross-card planes"),
				*StaticMesh.GetName());
		}

		Summary += BuildTrunkCrossCardSummary(CoverData.TrunkSplit, CoverData.TrunkPlaneCount, CoverData.Settings.TrunkCardAtlasScale);
		return Summary;
	}

	const TCHAR* GetTextureShootingMode()
	{
		return TEXT("GPU bake, per-plane tile UV, K-Means cluster projection");
	}

	FAtlasOutputSelection BuildAtlasOutputSelection(const UFoliageBakerBillboardCloudsSettings& EditorSettings)
	{
		FAtlasOutputSelection OutputSelection;
		OutputSelection.bColorAtlas = EditorSettings.bBakeBaseColorAlphaMask;
		OutputSelection.bNormalAtlas = EditorSettings.bBakeNormalMaskDepth;
		OutputSelection.bMaterialScalarAverages = true;
		return OutputSelection;
	}

	bool ValidateBillboardCloudsTextureParameterName(
		const bool bOutputEnabled,
		const FName ParameterName,
		const FString& OutputLabel,
		TSet<FName>& UsedParameterNames,
		FString& OutError)
	{
		if (!bOutputEnabled)
		{
			return true;
		}
		if (ParameterName.IsNone())
		{
			OutError = FString::Printf(
				TEXT("The %s texture output is enabled, but its material texture parameter name is None."),
				*OutputLabel);
			return false;
		}
		if (UsedParameterNames.Contains(ParameterName))
		{
			OutError = FString::Printf(
				TEXT("Material texture parameter name '%s' is assigned to more than one enabled texture output."),
				*ParameterName.ToString());
			return false;
		}
		UsedParameterNames.Add(ParameterName);
		return true;
	}

	bool ValidateBillboardCloudsBakeRequest(
		const UFoliageBakerBillboardCloudsSettings& Settings,
		FString& OutError)
	{
		const FAtlasOutputSelection OutputSelection =
			BuildAtlasOutputSelection(Settings);
		if (!OutputSelection.HasAnyOutput())
		{
			OutError = TEXT(
				"No atlas outputs selected. Enable BaseColor/AlphaMask or Normal/Mask/Depth in the Billboard Clouds tool panel.");
			return false;
		}
		if (Settings.TextureResolutionMode
				== EFoliageBakerTextureResolutionMode::AutoWorldTexelSize
			&& (!FMath::IsFinite(Settings.TargetTexelsPerMeter)
				|| Settings.TargetTexelsPerMeter <= 0.0))
		{
			OutError = TEXT("Target Texels Per Meter must be greater than zero.");
			return false;
		}

		TSet<FName> UsedTextureParameterNames;
		return ValidateBillboardCloudsTextureParameterName(
				OutputSelection.bColorAtlas,
				Settings.ColorAtlasTextureParameterName,
				TEXT("BaseColor/AlphaMask"),
				UsedTextureParameterNames,
				OutError)
			&& ValidateBillboardCloudsTextureParameterName(
				OutputSelection.bNormalAtlas,
				Settings.NormalMaskDepthTextureParameterName,
				TEXT("Normal/Mask/Depth"),
				UsedTextureParameterNames,
				OutError);
	}

	bool BuildProxyPlaneCoverData(
		const UStaticMesh& StaticMesh,
		const UFoliageBakerBillboardCloudsSettings& EditorSettings,
		FProxyPlaneCoverBuildData& OutData,
		FString& OutError)
	{
		if (!FFoliageBakerSourceMeshReader::Read(
				StaticMesh,
				EditorSettings.SourceLODIndex,
				EditorSettings.bOverrideBakeStaticSwitch,
				EditorSettings.BakeStaticSwitchOverrides,
				OutData,
				OutError))
		{
			return false;
		}

		OutData.Settings = BuildSettingsForMesh(
			OutData.FixedFrameWPOBounds,
			EditorSettings);
		OutData.KMeansSettings = BuildKMeansSettings(EditorSettings);
		const int32 RequestedTrunkPlaneCount = FMath::Clamp(EditorSettings.TrunkCardPlaneCount, 2, 8);
		OutData.TrunkSplit = SplitTrianglesForTrunkCards(
			StaticMesh,
			OutData.Triangles,
			EditorSettings.bEnableTrunkCards,
			EditorSettings.TrunkCardMaterialKeywords);
		check(
			OutData.Triangles.Num()
				== OutData.FixedFrameWPOTriangles.Num());
		for (int32 TriangleIndex = 0;
			TriangleIndex < OutData.Triangles.Num();
			++TriangleIndex)
		{
			OutData.FixedFrameWPOTriangles[TriangleIndex].bIsTrunk =
				OutData.Triangles[TriangleIndex].bIsTrunk;
			OutData.FixedFrameWPOTriangles[TriangleIndex].bTrunkCardOnly =
				OutData.Triangles[TriangleIndex].bTrunkCardOnly;
		}

		if (!OutData.TrunkSplit.BillboardTriangles.IsEmpty())
		{
			OutData.BillboardResult = UE::FoliageBaker::BillboardClouds::BuildKMeansPlaneCover(
				OutData.TrunkSplit.BillboardTriangles,
				OutData.KMeansSettings);
			OutData.ProxyResult = RemapPlaneCoverResultToSourceTriangles(OutData.BillboardResult, OutData.TrunkSplit.BillboardToSourceTriangleIndices, OutData.Triangles.Num());
			OutData.bHasBillboardResult = true;
		}
		else
		{
			OutData.ProxyResult.SourceTriangleCount = OutData.Triangles.Num();
		}

		OutData.TrunkPlaneCount = AppendTrunkCrossCardPlanes(OutData.Triangles, OutData.TrunkSplit.TrunkTriangleIndices, RequestedTrunkPlaneCount, OutData.ProxyResult);
		if (OutData.ProxyResult.Planes.IsEmpty())
		{
			OutError = TEXT("no Billboard Clouds planes or trunk card planes were generated.");
			return false;
		}

		return true;
	}

	bool BuildProxyMeshData(
		const FProxyPlaneCoverBuildData& CoverData,
		FProxyMeshBuildData& OutData,
		FString& OutError)
	{
		return UE::FoliageBaker::PlaneCover::BuildPlaneProxyMeshDescription(
			CoverData.Triangles,
			CoverData.FixedFrameWPOTriangles,
			CoverData.ProxyResult,
			CoverData.Settings,
			OutData.MeshDescription,
			OutData.Stats,
			OutError,
			OutData.PlaneInfos);
	}

	bool BuildProxyTextureData(
		const UStaticMesh& StaticMesh,
		UMaterialInstanceConstant& TemplateMaterialInstance,
		const UFoliageBakerBillboardCloudsSettings& EditorSettings,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const FProxyPlaneCoverBuildData& CoverData,
		FProxyMeshBuildData& MeshData,
		const FFoliageBakerGeneratedAssetOutputFolders& OutputFolders,
		const FFoliageBakerExistingAssetDecision& AssetDecision,
		FProxyTextureBuildData& OutData,
		FString& OutError)
	{
		OutData.OutputSelection = BuildAtlasOutputSelection(EditorSettings);
		int32 AlphaAwareCroppedPlaneCount = 0;
		if (CoverData.Settings.bEnableAlphaAwareTileCrop && !MeshData.PlaneInfos.IsEmpty())
		{
			FAtlasOutputSelection CropOutputSelection;
			CropOutputSelection.bColorAtlas = true;

			TArray<UE::FoliageBaker::PlaneCover::FPlaneProxyTileCrop> TileCrops;
			if (CoverData.Settings.TextureResolutionMode
				== EFoliageBakerTextureResolutionMode::AutoWorldTexelSize)
			{
				const UE::FoliageBaker::ProjectedAtlasBake::FInputs CropInputs(
					StaticMesh,
					CoverData.SourceLODBounds,
					CoverData.FixedFrameWPOBounds,
					CoverData.Triangles,
					CoverData.BakeMaterialOverrides,
					MeshData.PlaneInfos,
					MeshData.Stats,
					CoverData.Settings);
				const UE::FoliageBaker::ProjectedAtlasBake::FPolicy CropPolicy =
					BuildBillboardAtlasPolicy(CropOutputSelection);
				UE::FoliageBaker::ProjectedAtlasBake::FTargetDensityAlphaCropStats
					TargetDensityCropStats;
				if (!UE::FoliageBaker::ProjectedAtlasBake::BuildTargetDensityAlphaAwareTileCrops(
						CropInputs,
						CropPolicy,
						CoverData.Settings.AlphaAwareTileCropGuardPixels,
						1,
						TileCrops,
						TargetDensityCropStats,
						OutError))
				{
					return false;
				}
				AlphaAwareCroppedPlaneCount =
					TargetDensityCropStats.CroppedPlaneCount;
				if (TargetDensityCropStats.ResolutionLimitedPrepassPlaneCount > 0)
				{
					UE_LOG(
						LogFoliageBakerBillboardClouds,
						Warning,
						TEXT("%s target-density alpha crop prepass limited %d plane(s) to %d pixels."),
						*StaticMesh.GetName(),
						TargetDensityCropStats.ResolutionLimitedPrepassPlaneCount,
						UE::FoliageBaker::TextureResolution::
							MaximumSupportedAtlasResolution);
				}
			}
			else
			{
				TArray<FColor> CropAtlasPixels;
				TArray<FColor> CropNormalPixels;
				FAtlasBakeStats CropStats;
				if (!BakeBillboardAtlasGPU(
						StaticMesh,
						CoverData.SourceLODBounds,
						CoverData.FixedFrameWPOBounds,
						CoverData.Triangles,
						CoverData.BakeMaterialOverrides,
						MeshData.PlaneInfos,
						MeshData.Stats,
						CoverData.Settings,
						CropOutputSelection,
						CropAtlasPixels,
						CropNormalPixels,
						CropStats,
						OutError))
				{
					return false;
				}
				AlphaAwareCroppedPlaneCount =
					UE::FoliageBaker::Atlas::BuildAlphaAwareTileCrops(
						CropAtlasPixels,
						CropStats.Width,
						CropStats.Height,
						MeshData.PlaneInfos,
						CoverData.Settings.AlphaAwareTileCropGuardPixels,
						1,
						TileCrops);
			}

			if (AlphaAwareCroppedPlaneCount > 0)
			{
				if (!UE::FoliageBaker::PlaneCover::ApplyPlaneProxyTileCropsAndRebuildMeshDescription(
					MeshData.PlaneInfos,
					TileCrops,
					CoverData.Settings,
					MeshData.MeshDescription,
					MeshData.Stats,
					OutError))
				{
					return false;
				}
			}
		}

		if (!BakeBillboardAtlasGPU(
			StaticMesh,
			CoverData.SourceLODBounds,
			CoverData.FixedFrameWPOBounds,
			CoverData.Triangles,
			CoverData.BakeMaterialOverrides,
			MeshData.PlaneInfos,
			MeshData.Stats,
			CoverData.Settings,
			OutData.OutputSelection,
			OutData.AtlasPixels,
			OutData.NormalAtlasPixels,
			OutData.AtlasStats,
			OutError))
		{
			return false;
		}
		OutData.AtlasStats.AlphaAwareCroppedPlanes = AlphaAwareCroppedPlaneCount;
		OutData.AtlasStats.AlphaAwareTileCropGuardPixels = CoverData.Settings.bEnableAlphaAwareTileCrop
			? CoverData.Settings.AlphaAwareTileCropGuardPixels
			: 0;

		if (OutData.OutputSelection.bColorAtlas)
		{
			OutData.AtlasTexture =
				UE::FoliageBaker::ProxyAssets::CreateColorPlaneAtlasTexture(
					StaticMesh,
					AssetTransaction,
					EditorSettings,
					OutputFolders,
					AssetDecision,
					EditorSettings.bPreserveAlphaMaskValues
						? FMath::Clamp(
							EditorSettings.MipMaskCoverageThreshold,
							0.01f,
							1.0f)
						: 0.0f,
					OutData.AtlasPixels,
					FIntPoint(
						OutData.AtlasStats.Width,
						OutData.AtlasStats.Height),
					MeshData.PlaneInfos,
					OutError);
			if (!OutData.AtlasTexture)
			{
				return false;
			}
		}

		if (OutData.OutputSelection.bNormalAtlas)
		{
			OutData.NormalAtlasTexture =
				UE::FoliageBaker::ProxyAssets::CreateNormalPlaneAtlasTexture(
					StaticMesh,
					AssetTransaction,
					EditorSettings,
					OutputFolders,
					AssetDecision,
					OutData.NormalAtlasPixels,
					FIntPoint(
						OutData.AtlasStats.Width,
						OutData.AtlasStats.Height),
					MeshData.PlaneInfos,
					OutError);
			if (!OutData.NormalAtlasTexture)
			{
				return false;
			}
		}

		FFoliageBakerMaterialInstanceAssetParams MaterialParams =
			UE::FoliageBaker::ProxyAssets::MakeMaterialInstanceAssetParams(
				EditorSettings,
				OutputFolders,
				AssetDecision);
		if (OutData.OutputSelection.bMaterialScalarAverages)
		{
			if (!UE::FoliageBaker::MaterialResolver::ResolveTrunkLeafMaterialScalarParameters(
					OutData.AtlasStats.MaterialAverages,
					UE::FoliageBaker::ProxyAssets::GetTrunkLeafParameterNames(
						EditorSettings),
					MaterialParams.ScalarParameterValues,
					OutError))
			{
				return false;
			}
		}
		// Match the local-space depth half extent used by the tile projection.
		MaterialParams.ScalarParameterValues.Add({
			EditorSettings.DepthBoundsScaleParameterName,
			static_cast<float>(FMath::Max(
				static_cast<double>(CoverData.FixedFrameWPOBounds.SphereRadius),
				UE_DOUBLE_SMALL_NUMBER))
		});
		OutData.Material = FFoliageBakerAssetBuilder::CreateMaterialInstanceAsset(
			StaticMesh,
			AssetTransaction,
			MaterialParams,
			TemplateMaterialInstance,
			OutData.AtlasTexture,
			OutData.NormalAtlasTexture,
			OutError);
		return OutData.Material != nullptr;
	}

	bool CreateProxyMeshAssetBundle(
		UStaticMesh& StaticMesh,
		const FFoliageBakerSourceLODAssetParams& SourceLODAssetParams,
		const FString& SeparateMeshAssetSuffix,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const FProxyMeshBuildData& MeshData,
		const FProxyTextureBuildData& TextureData,
		const FFoliageBakerMeshOutputSelection& MeshOutputSelection,
		const FFoliageBakerExistingAssetDecision& AssetDecision,
		FProxyAssetBuildResult& OutResult,
		FString& OutError)
	{
		OutResult.MeshOutputMode = MeshOutputSelection.OutputMode;

		if (MeshOutputSelection.OutputMode == EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset)
		{
			FFoliageBakerStaticMeshAssetParams MeshParams;
			MeshParams.AssetNameSuffix = SeparateMeshAssetSuffix;
			MeshParams.ExistingAssetPolicy =
				AssetDecision.ExistingAssetPolicy;
			MeshParams.AssetNameVersion = AssetDecision.AssetNameVersion;
			MeshParams.DesiredUVChannelCount = 3;
			OutResult.ProxyMesh = FFoliageBakerAssetBuilder::CreateStaticMeshAsset(
				StaticMesh,
				AssetTransaction,
				MeshParams,
				MeshData.MeshDescription,
				*TextureData.Material,
				OutError);
			if (!OutResult.ProxyMesh)
			{
				return false;
			}
		}
		else
		{
			int32 InstalledLODIndex = INDEX_NONE;
			if (!FFoliageBakerAssetBuilder::InstallMeshDescriptionAsSourceMeshLOD(
				StaticMesh,
				AssetTransaction,
				SourceLODAssetParams,
				MeshData.MeshDescription,
				*TextureData.Material,
				InstalledLODIndex,
				OutError))
			{
				return false;
			}

			OutResult.ProxyMesh.Reset(&StaticMesh);
			OutResult.SourceMeshLODIndex = InstalledLODIndex;
		}

		OutResult.AtlasTexture = TextureData.AtlasTexture;
		OutResult.NormalAtlasTexture = TextureData.NormalAtlasTexture;
		OutResult.Material = TextureData.Material;
		return true;
	}

	FString BuildProxySuccessReport(
		const UStaticMesh& StaticMesh,
		const UFoliageBakerBillboardCloudsSettings& EditorSettings,
		const FProxyPlaneCoverBuildData& CoverData,
		const FProxyMeshBuildData& MeshData,
		const FProxyTextureBuildData& TextureData,
		const FProxyAssetBuildResult& AssetResult)
	{
		const FString BaseAtlasPath = TextureData.AtlasTexture ? TextureData.AtlasTexture->GetPathName() : TEXT("disabled");
		const FString NormalAtlasPath = TextureData.NormalAtlasTexture ? TextureData.NormalAtlasTexture->GetPathName() : TEXT("disabled");
		const FString MeshOutputDetails = AssetResult.MeshOutputMode == EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset
			? FString::Printf(TEXT("%s: %s"), UE::FoliageBaker::GetMeshOutputModeText(AssetResult.MeshOutputMode), *AssetResult.ProxyMesh->GetPathName())
			: FString::Printf(TEXT("%s %d on %s"), UE::FoliageBaker::GetMeshOutputModeText(AssetResult.MeshOutputMode), AssetResult.SourceMeshLODIndex, *AssetResult.ProxyMesh->GetPathName());
		const TCHAR* MeshBuildPathDetails = AssetResult.MeshOutputMode == EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset
			? TEXT("BuildFromMeshDescriptions full build path")
			: TEXT("source StaticMesh LOD MeshDescription commit");
		const FString MaterialParameterDetails = FString::Printf(
			TEXT("BaseColor/AlphaMask=%s, Normal/Mask/Depth=%s"),
			*EditorSettings.ColorAtlasTextureParameterName.ToString(),
			*EditorSettings.NormalMaskDepthTextureParameterName.ToString());
		const FString MaterialScalarDetails =
			UE::FoliageBaker::MaterialResolver::BuildTrunkLeafMaterialAveragesReport(
				TextureData.AtlasStats.MaterialAverages,
				UE::FoliageBaker::ProxyAssets::GetTrunkLeafParameterNames(
					EditorSettings));
		const double MinimumActualTexelsPerMeter =
			UE::FoliageBaker::TextureResolution::
				WorldTexelSizeCmToTexelsPerMeter(
					MeshData.Stats.MaximumWorldTexelSizeCm);
		const double MaximumActualTexelsPerMeter =
			UE::FoliageBaker::TextureResolution::
				WorldTexelSizeCmToTexelsPerMeter(
					MeshData.Stats.MinimumWorldTexelSizeCm);
		const FString ResolutionDetails =
			EditorSettings.TextureResolutionMode
				== EFoliageBakerTextureResolutionMode::AutoWorldTexelSize
			? FString::Printf(
				TEXT("auto texels per meter, target=%.2f texels/m, actual range=%.2f-%.2f texels/m%s"),
				EditorSettings.TargetTexelsPerMeter,
				MinimumActualTexelsPerMeter,
				MaximumActualTexelsPerMeter,
				MinimumActualTexelsPerMeter
						< EditorSettings.TargetTexelsPerMeter / 1.001
					? TEXT(", target exceeded by atlas limit or trunk scale")
					: TEXT(""))
			: FString::Printf(
				TEXT("manual atlas resolution, actual range=%.2f-%.2f texels/m"),
				MinimumActualTexelsPerMeter,
				MaximumActualTexelsPerMeter);
		const TCHAR* AlphaCropDetails = !EditorSettings.bEnableAlphaAwareTileCrop
			? TEXT("disabled")
			: EditorSettings.TextureResolutionMode
					== EFoliageBakerTextureResolutionMode::AutoWorldTexelSize
				? TEXT("target-density per-plane prepass before packing; front/back bounds are conservatively merged when present")
				: TEXT("packed-atlas prepass before repacking; front/back bounds are conservatively merged when present");

		FFoliageBakerBakeReport Report(
			BuildBillboardCloudsOrTrunkSummary(StaticMesh, CoverData));
		Report.Add(
			TEXT("source LOD"),
			FString::Printf(
				TEXT("%d, selected-LOD bounds radius: %.3f cm"),
				CoverData.SourceLODIndex,
				CoverData.FixedFrameWPOBounds.SphereRadius));
		if (!TextureData.AtlasStats.MaterialAlphaPolicyDetails.IsEmpty())
		{
			Report.AddLine(
				TEXT("alpha policy:")
					+ TextureData.AtlasStats.MaterialAlphaPolicyDetails);
		}
		Report.Add(
			TEXT("mesh output"),
			MeshOutputDetails);
		Report.Add(
			TEXT("source WPO"),
			FString::Printf(
				TEXT("material shader GPU Time/RealTime=0, evaluated vertices=%d, non-finite culled triangles=%d, maximum displacement=%.3f cm"),
				CoverData.WorldPositionOffsetStats.EvaluatedVertexCount,
				CoverData.WorldPositionOffsetStats.NonFiniteCulledTriangleCount,
				CoverData.WorldPositionOffsetStats.MaximumDisplacement));
		Report.Add(
			TEXT("source bake static switches"),
			CoverData.BakeMaterialOverrides.BuildReportDetails());
		Report.Add(
			TEXT("proxy planes"),
			FString::Printf(
				TEXT("%d, quads: %d, triangles: %d"),
				MeshData.Stats.PlaneCount,
				MeshData.Stats.QuadCount,
				MeshData.Stats.TriangleCount));
		Report.Add(
			TEXT("atlas size"),
			FString::Printf(
				TEXT("%dx%d, largest tile=%d, tile fill=automatic nearest covered pixel, packed tile usage=%.1f%%, front tiles=%d, back tiles=%d, painted pixels=%d, alpha-cropped planes=%d, crop guard=%d px, rasterized refs=%d, crack-reduction refs=%d, masked refs=%d, shooting=%s, resolve=shared per-tile RDG masked depth; primary and crack-reduction geometry compete in the same depth target"),
				TextureData.AtlasStats.Width,
				TextureData.AtlasStats.Height,
				TextureData.AtlasStats.TileResolution,
				TextureData.AtlasStats.PackedTileUtilizationPercent,
				TextureData.AtlasStats.FrontTileCount,
				TextureData.AtlasStats.BackTileCount,
				TextureData.AtlasStats.PaintedPixels,
				TextureData.AtlasStats.AlphaAwareCroppedPlanes,
				TextureData.AtlasStats.AlphaAwareTileCropGuardPixels,
				TextureData.AtlasStats.RasterizedTriangleReferences,
				TextureData.AtlasStats.CrackReductionTriangleReferences,
				TextureData.AtlasStats.MaskedMaterialBakeReferences,
				GetTextureShootingMode()));
		Report.Add(
			TEXT("resolution"),
			ResolutionDetails);
		Report.Add(
			TEXT("alpha crop"),
			AlphaCropDetails);
		Report.Add(
			TEXT("base color / alpha mask atlas"),
			FString::Printf(
				TEXT("%s, RGB=BaseColor, A=background 0, visible surface 1 (255)"),
				*BaseAtlasPath));
		Report.Add(
			TEXT("normal/mask/depth atlas"),
			FString::Printf(
				TEXT("%s, RG=octahedral object/local-space normal, B=trunk 0.5 (128), leaf 1 (255), A=shared fixed-frame WPO bounds linear depth (near 1, far 0, uncovered 0.5); source WPO uses the same material shader path for capture and formal bake"),
				*NormalAtlasPath));
		Report.Add(
			TEXT("material scalar averages"),
			MaterialScalarDetails);
		Report.Add(
			TEXT("trunk/leaf classification"),
			TEXT("NormalMask.B and UV2, trunk mask=0.5 (128), leaf mask=1 (255), UV2 trunk=(0,0), billboard/leaf=(1,0)"));
		Report.Add(
			TEXT("atlas UVs"),
			TEXT("UV0 front-side tile, UV1 back-side tile; UV1 mirrors UV0 when double-sided bake is off for that plane"));
		Report.Add(
			TEXT("material instance"),
			FString::Printf(
				TEXT("%s (child of the Parent Material Instance; texture parameters: %s)"),
				*TextureData.Material->GetPathName(),
				*MaterialParameterDetails));
		Report.Add(
			TEXT("normal bake input triangles"),
			FString::Printf(
				TEXT("%d / %d"),
				MeshData.Stats.SourceShadingNormalTriangleCount,
				MeshData.Stats.SourceTriangleCount));
		Report.Add(
			TEXT("proxy normal avg dot(plane, shading)"),
			FString::Printf(
				TEXT("%.3f, angle: %.1f deg"),
				MeshData.Stats.AveragePlaneToShadingNormalDot,
				MeshData.Stats.AveragePlaneToShadingNormalAngleDegrees));
		Report.Add(
			TEXT("proxy build"),
			FString::Printf(
				TEXT("%s, recompute normals/tangents off, collision generation off, lightmap UV generation off, distance fields on"),
				MeshBuildPathDetails));
		Report.Add(
			TEXT("proxy winding"),
			TEXT("reversed UE front-face order, source-facing normals"));
		return Report.ToString();
	}

	FProxyAssetBuildResult BuildBillboardCloudProxyAsset(
		UStaticMesh& StaticMesh,
		UMaterialInstanceConstant& MaterialTemplate,
		const UFoliageBakerBillboardCloudsSettings& EditorSettings,
		const FFoliageBakerProxyPreflightResult& PreflightResult)
	{
		FString Error;
		if (!ValidateBillboardCloudsBakeRequest(EditorSettings, Error))
		{
			return MakeProxyBuildFailure(StaticMesh, Error);
		}

		FProxyPlaneCoverBuildData CoverData;
		if (!BuildProxyPlaneCoverData(StaticMesh, EditorSettings, CoverData, Error))
		{
			return MakeProxyBuildFailure(StaticMesh, Error);
		}

		FProxyMeshBuildData MeshData;
		if (!BuildProxyMeshData(CoverData, MeshData, Error))
		{
			return MakeProxyBuildFailure(StaticMesh, Error);
		}

		FProxyTextureBuildData TextureData;
		FFoliageBakerAssetTransaction AssetTransaction;
		if (!BuildProxyTextureData(
				StaticMesh,
				MaterialTemplate,
				EditorSettings,
				AssetTransaction,
				CoverData,
				MeshData,
				PreflightResult.OutputFolders,
				PreflightResult.ExistingAssetDecision,
				TextureData,
				Error))
		{
			return MakeProxyBuildFailure(StaticMesh, Error);
		}

		FProxyAssetBuildResult Result;
		if (!CreateProxyMeshAssetBundle(
				StaticMesh,
				PreflightResult.SourceLODAssetParams,
				PreflightResult.SeparateMeshAssetSuffix,
				AssetTransaction,
				MeshData,
				TextureData,
				PreflightResult.MeshOutputSelection,
				PreflightResult.ExistingAssetDecision,
				Result,
				Error))
		{
			return MakeProxyBuildFailure(StaticMesh, Error);
		}
		AssetTransaction.Commit();

		Result.bSucceeded = true;
		Result.Report = BuildProxySuccessReport(StaticMesh, EditorSettings, CoverData, MeshData, TextureData, Result);
		UE_LOG(LogFoliageBakerBillboardClouds, Display, TEXT("\n%s"), *Result.Report);
		return Result;
	}

	void AppendProxyCreatedAssets(
		const FProxyAssetBuildResult& BuildResult,
		TArray<TStrongObjectPtr<UObject>>& OutCreatedAssets)
	{
		if (BuildResult.ProxyMesh)
		{
			OutCreatedAssets.Add(BuildResult.ProxyMesh);
		}
		if (BuildResult.AtlasTexture)
		{
			OutCreatedAssets.Add(BuildResult.AtlasTexture);
		}
		if (BuildResult.NormalAtlasTexture)
		{
			OutCreatedAssets.Add(BuildResult.NormalAtlasTexture);
		}
		if (BuildResult.Material)
		{
			OutCreatedAssets.Add(BuildResult.Material);
		}
	}
}

bool FFoliageBakerBillboardCloudsBaker::HasAnyAtlasOutput(
	const UFoliageBakerBillboardCloudsSettings& Settings)
{
	return BuildAtlasOutputSelection(Settings).HasAnyOutput();
}

FFoliageBakerProxyPreflightRequest FFoliageBakerBillboardCloudsBaker::BuildPreflightRequest(
	const UFoliageBakerBillboardCloudsSettings& Settings)
{
	return FFoliageBakerProxyPreflight::MakeRequest(
		Settings,
		BuildSourceLODAssetParams(Settings),
		TEXT("_BillboardCloudProxy"),
		TOptional<FString>());
}

FFoliageBakerBillboardCloudsBakeResult FFoliageBakerBillboardCloudsBaker::Bake(
	UStaticMesh& StaticMesh,
	UMaterialInstanceConstant& MaterialTemplate,
	const UFoliageBakerBillboardCloudsSettings& Settings,
	const FFoliageBakerProxyPreflightResult& PreflightResult)
{
	const FProxyAssetBuildResult BuildResult =
		BuildBillboardCloudProxyAsset(
			StaticMesh,
			MaterialTemplate,
			Settings,
			PreflightResult);
	FFoliageBakerBillboardCloudsBakeResult Result;
	Result.bSucceeded = BuildResult.bSucceeded;
	Result.Report = BuildResult.Report;
	if (BuildResult.bSucceeded)
	{
		AppendProxyCreatedAssets(BuildResult, Result.CreatedAssets);
	}
	return Result;
}
