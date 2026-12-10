#include "FoliageBakerCardBaker.h"

#include "FoliageBakerAssetBuilder.h"
#include "FoliageBakerBakeReport.h"
#include "FoliageBakerAtlasTools.h"
#include "FoliageBakerCardAtlas.h"
#include "FoliageBakerCardGeometry.h"
#include "FoliageBakerMaterialResolver.h"
#include "FoliageBakerMultiBillboardLayout.h"
#include "FoliageBakerPlaneCover.h"
#include "FoliageBakerPRTShadow.h"
#include "FoliageBakerProjectedAtlasBake.h"
#include "FoliageBakerProxyAssets.h"
#include "FoliageBakerProxyPreflight.h"
#include "FoliageBakerProxyGeometry.h"
#include "FoliageBakerSourceMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceConstant.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshResources.h"

DEFINE_LOG_CATEGORY_STATIC(LogFoliageBakerCards, Log, All);

namespace
{
	namespace CardAtlas = UE::FoliageBaker::Cards::Atlas;
	namespace CardGeometry = UE::FoliageBaker::Cards::Geometry;
	namespace ProjectedAtlasBake = UE::FoliageBaker::ProjectedAtlasBake;
	namespace PRTShadow = UE::FoliageBaker::PRTShadow;
	namespace MultiBillboardLayout = UE::FoliageBaker::Cards::MultiBillboardLayout;

	bool UsesSinglePlaneOneViewBillboard(
		const UFoliageBakerCardsSettings& Request)
	{
		return Request.Mode == EFoliageBakerCardMode::Billboard
			&& Request.BillboardMode
				== EFoliageBakerBillboardMode::SinglePlane;
	}

	bool UsesSinglePlaneTwoViewsBillboard(
		const UFoliageBakerCardsSettings& Request)
	{
		return Request.Mode == EFoliageBakerCardMode::Billboard
			&& Request.BillboardMode
				== EFoliageBakerBillboardMode::SinglePlaneTwoViews;
	}

	bool UsesMultiBillboard(const UFoliageBakerCardsSettings& Request)
	{
		return Request.Mode == EFoliageBakerCardMode::MultiBillboard;
	}

	// Billboard atlases store normals in each capture's Facing/Right/Up frame.
	// The billboard material turns that frame toward the camera, so the stored
	// normal does not depend on which local axis the capture looked along.
	// The other card modes are not rotated at runtime and keep object-space
	// normals.
	bool StoresNormalsInCaptureFrame(const UFoliageBakerCardsSettings& Request)
	{
		return Request.Mode == EFoliageBakerCardMode::Billboard;
	}

	int32 GetDesiredCardUVChannelCount(const UFoliageBakerCardsSettings& Request)
	{
		if (UsesSinglePlaneTwoViewsBillboard(Request) || UsesMultiBillboard(Request))
		{
			return 3;
		}
		// Cross Cards emit one one-sided quad per baked side, each with its own tile in UV0.
		return Request.Mode == EFoliageBakerCardMode::CrossCards ? 1 : 2;
	}

	FString GetCardMeshAssetSuffix(
		const UFoliageBakerCardsSettings& Request)
	{
		if (Request.Mode == EFoliageBakerCardMode::CrossCards)
		{
			return TEXT("_CrossCards");
		}
		if (UsesMultiBillboard(Request))
		{
			return TEXT("_MultiBillboard");
		}
		if (UsesSinglePlaneTwoViewsBillboard(Request))
		{
			return TEXT("_SinglePlaneTwoViews");
		}
		return TEXT("_Billboard");
	}

	UE::FoliageBaker::PlaneCover::FPlaneProxySettings BuildSettingsForMesh(
		const TArray<UE::FoliageBaker::PlaneCover::FSourceTriangle>& SourceTriangles,
		const UFoliageBakerCardsSettings& Request)
	{
		UE::FoliageBaker::PlaneCover::FPlaneProxySettings Settings;
		const int32 ClampedTextureResolution = FMath::Clamp(
			Request.TextureAtlasResolution,
			UE::FoliageBaker::TextureResolution::MinimumSupportedAtlasResolution,
			UE::FoliageBaker::TextureResolution::MaximumSupportedAtlasResolution);
		Settings.TextureResolutionMode = Request.TextureResolutionMode;
		Settings.TargetTexelsPerMeter = Request.TargetTexelsPerMeter;
		Settings.MinimumTextureAtlasResolution = Request.MinimumTextureAtlasResolution;
		Settings.TextureAtlasResolution = Request.bTrimUnusedAtlasSpace
			? ClampedTextureResolution
			: static_cast<int32>(
				1u << FMath::FloorLog2(static_cast<uint32>(ClampedTextureResolution)));
		Settings.DoubleSidedBakeMode = Request.Mode == EFoliageBakerCardMode::CrossCards
			? UE::FoliageBaker::PlaneCover::EDoubleSidedBakeMode::AllPlanes
			: UE::FoliageBaker::PlaneCover::EDoubleSidedBakeMode::Off;
		Settings.bEmitBackFaceGeometry = Request.Mode == EFoliageBakerCardMode::CrossCards;
		Settings.AtlasVConvention = UE::FoliageBaker::PlaneCover::EAtlasVConvention::GeometryMinVToTextureMaxV;
		Settings.TrunkCardAtlasScale = 1.0;
		FBoxSphereBounds SourceBounds(ForceInitToZero);
		FFoliageBakerSourceMeshReader::ComputeBounds(
			SourceTriangles,
			SourceBounds);
		Settings.ErrorTolerance = FMath::Max(0.01, static_cast<double>(SourceBounds.SphereRadius) * 1.0e-6);
		Settings.bEnableAlphaAwareTileCrop = true;
		Settings.AlphaAwareTileCropGuardPixels = FMath::Clamp(Request.AlphaCropGuardPixels, 2, 16);
		return Settings;
	}

	struct FTrunkLeafClassification
	{
		int32 MatchedMaterialCount = 0;
		int32 TrunkTriangleCount = 0;
		int32 LeafTriangleCount = 0;
		int32 LeafComponentCount = 0;
		int32 GeneratedClusterCount = 0;
		int32 GeneratedBillboardCount = 0;
	};

	FTrunkLeafClassification ClassifyTrianglesForTrunkLeafMask(
		const UStaticMesh& StaticMesh,
		TArray<UE::FoliageBaker::PlaneCover::FSourceTriangle>& SourceTriangles,
		const TArray<FString>& RawKeywords)
	{
		FTrunkLeafClassification Classification;
		const UE::FoliageBaker::MaterialResolver::FMaterialKeywordMatchResult MaterialMatches =
			UE::FoliageBaker::MaterialResolver::ResolveMaterialKeywordMatches(StaticMesh, RawKeywords);
		Classification.MatchedMaterialCount = MaterialMatches.MatchedMaterialCount;

		for (UE::FoliageBaker::PlaneCover::FSourceTriangle& Triangle : SourceTriangles)
		{
			const bool bIsTrunk = MaterialMatches.IsMatch(Triangle.MaterialIndex);
			Triangle.bIsTrunk = bIsTrunk;
			if (bIsTrunk)
			{
				++Classification.TrunkTriangleCount;
			}
		}

		return Classification;
	}

	using FAtlasOutputSelection = UE::FoliageBaker::MaterialResolver::FMaterialOutputSelection;

	using FAtlasBakeStats = UE::FoliageBaker::ProjectedAtlasBake::FStats;

	UE::FoliageBaker::ProjectedAtlasBake::FPolicy BuildCardAtlasPolicy(
		const FAtlasOutputSelection& OutputSelection,
		const bool bConvertNormalsToCaptureFrame)
	{
		UE::FoliageBaker::ProjectedAtlasBake::FPolicy Policy;
		Policy.OutputSelection = OutputSelection;
		Policy.bConvertNormalsToCaptureFrame = bConvertNormalsToCaptureFrame;
		Policy.DiagnosticName = TEXT("Card atlas");
		Policy.MaterialAlphaPolicyDetails =
			TEXT("\n    card BaseColor/source-triangle-id/normal=per-tile source masked shader with shared GPU depth; all materials compete in one depth buffer; no CPU material-property fallback");
		return Policy;
	}

	struct FProxyPlaneCoverBuildData : FFoliageBakerSourceMeshData
	{
		TArray<UE::FoliageBaker::PlaneCover::FSourceTriangle> RetainedTrunkTriangles;
		UE::FoliageBaker::PlaneCover::FPlaneProxySettings Settings;
		FTrunkLeafClassification TrunkLeafClassification;
		UE::FoliageBaker::PlaneCover::FPlaneProxySet ProxyResult;
		TArray<int32> MultiBillboardPlaneClusterIndices;
		TArray<FVector> MultiBillboardClusterCenters;
	};

	struct FProxyMeshBuildData : FFoliageBakerProxyGeometry
	{
		// The inherited geometry stays in capture space through atlas baking.
		TArray<int32> MultiBillboardPlaneGroupIndices;
		// Runtime-only UV payloads and retained trunk geometry live in this copy.
		FMeshDescription OutputMeshDescription;
		UE::FoliageBaker::PlaneCover::FPlaneProxyMeshStats OutputStats;
		TArray<FFoliageBakerMeshMaterialSlot> AdditionalMaterialSlots;
		int32 OriginalTrunkTriangleCount = 0;
		int32 ReducedTrunkTriangleCount = 0;
		int32 RetainedTrunkUVChannelCount = 0;
	};

	struct FProxyAtlasBuildData
	{
		FAtlasOutputSelection OutputSelection;
		TArray<FColor> AtlasPixels;
		TArray<FColor> NormalAtlasPixels;
		TArray<FColor> PRTShadowPixels;
		FAtlasBakeStats AtlasStats;
	};

	struct FProxyMaterialRecipe
	{
		TArray<UE::FoliageBaker::MaterialResolver::FMaterialScalarParameterValue>
			ScalarParameterValues;
		TArray<FFoliageBakerMaterialInstanceAssetParams::FVectorParameterValue>
			VectorParameterValues;
		TOptional<bool> TwoSidedOverride;
	};

	struct FProxyMaterialAssetData
	{
		TStrongObjectPtr<UTexture2D> AtlasTexture;
		TStrongObjectPtr<UTexture2D> NormalAtlasTexture;
		TStrongObjectPtr<UTexture2D> PRTShadowTexture;
		TStrongObjectPtr<UMaterialInstanceConstant> Material;
	};

	bool ResolveMultiBillboardPlaneGroups(
		const FProxyPlaneCoverBuildData& CoverData,
		const FProxyMeshBuildData& MeshData,
		TArray<int32>& OutPlaneGroupIndices,
		FString& OutError)
	{
		OutPlaneGroupIndices.Reset();
		OutPlaneGroupIndices.Reserve(MeshData.PlaneInfos.Num());
		for (const UE::FoliageBaker::PlaneCover::FPlaneProxyPlaneInfo& PlaneInfo :
			MeshData.PlaneInfos)
		{
			if (!CoverData.MultiBillboardPlaneClusterIndices.IsValidIndex(
				PlaneInfo.SourcePlaneIndex))
			{
				OutError = FString::Printf(
					TEXT("MultiBillboard plane %d has no valid cluster mapping."),
					PlaneInfo.SourcePlaneIndex);
				return false;
			}
			const int32 ClusterIndex =
				CoverData.MultiBillboardPlaneClusterIndices[PlaneInfo.SourcePlaneIndex];
			if (!CoverData.MultiBillboardClusterCenters.IsValidIndex(ClusterIndex))
			{
				OutError = FString::Printf(
					TEXT("MultiBillboard plane %d references invalid cluster %d."),
					PlaneInfo.SourcePlaneIndex,
					ClusterIndex);
				return false;
			}
			OutPlaneGroupIndices.Add(ClusterIndex);
		}
		return true;
	}

	struct FProxyAssetBuildResult
	{
		bool bSucceeded = false;
		FString Report;
		TStrongObjectPtr<UStaticMesh> ProxyMesh;
		EFoliageBakerMeshAssetOutputMode MeshOutputMode = EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset;
		int32 SourceMeshLODIndex = INDEX_NONE;
		TStrongObjectPtr<UTexture2D> AtlasTexture;
		TStrongObjectPtr<UTexture2D> NormalAtlasTexture;
		TStrongObjectPtr<UTexture2D> PRTShadowTexture;
		TStrongObjectPtr<UMaterialInstanceConstant> Material;
	};

	FProxyAssetBuildResult MakeProxyBuildFailure(const UStaticMesh& StaticMesh, const FString& Error)
	{
		FProxyAssetBuildResult Result;
		Result.Report = FFoliageBakerBakeReport::MakeFailure(StaticMesh.GetName(), Error);
		UE_LOG(LogFoliageBakerCards, Warning, TEXT("%s"), *Result.Report);
		return Result;
	}

	FAtlasOutputSelection BuildAtlasOutputSelection(const UFoliageBakerCardsSettings& Settings)
	{
		FAtlasOutputSelection Selection;
		Selection.bColorAtlas = Settings.bBakeBaseColorAlphaMask;
		Selection.bNormalAtlas = Settings.bBakeNormalMaskDepth;
		Selection.bMaterialScalarAverages = true;
		return Selection;
	}

	FVector ResolveSingleCaptureNormal(const EFoliageBakerSingleCaptureAxis Axis)
	{
		switch (Axis)
		{
		case EFoliageBakerSingleCaptureAxis::NegativeX: return FVector(-1.0, 0.0, 0.0);
		case EFoliageBakerSingleCaptureAxis::PositiveY: return FVector(0.0, 1.0, 0.0);
		case EFoliageBakerSingleCaptureAxis::NegativeY: return FVector(0.0, -1.0, 0.0);
		case EFoliageBakerSingleCaptureAxis::PositiveX:
		default: return FVector(1.0, 0.0, 0.0);
		}
	}

	FVector RotateHorizontalNormal90Degrees(const FVector& Normal)
	{
		return FVector(-Normal.Y, Normal.X, 0.0).GetSafeNormal();
	}

	FFoliageBakerSourceLODAssetParams BuildSourceLODAssetParams(
		const UFoliageBakerCardsSettings& Request)
	{
		FFoliageBakerSourceLODAssetParams Params;
		Params.SourceLODIndex = Request.SourceLODIndex;
		Params.DesiredUVChannelCount = GetDesiredCardUVChannelCount(Request);
		Params.RebuildLODMetadataKey = Request.Mode == EFoliageBakerCardMode::CrossCards
			? FName(TEXT("FoliageBaker.CrossCardsLOD"))
			: UsesMultiBillboard(Request)
				? FName(TEXT("FoliageBaker.MultiBillboardLOD"))
				: UsesSinglePlaneTwoViewsBillboard(Request)
					? FName(TEXT("FoliageBaker.SinglePlaneTwoViewsBillboardLOD"))
					: FName(TEXT("FoliageBaker.BillboardLOD"));
		return Params;
	}

	bool BuildProxyPlaneCoverData(
		const UStaticMesh& StaticMesh,
		const UFoliageBakerCardsSettings& EditorSettings,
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

		if (UsesMultiBillboard(EditorSettings))
		{
			const UE::FoliageBaker::MaterialResolver::FMaterialKeywordMatchResult LeafMaterialMatches =
				UE::FoliageBaker::MaterialResolver::ResolveMaterialKeywordMatches(
					StaticMesh,
					EditorSettings.LeafMaterialKeywords);
			OutData.TrunkLeafClassification.MatchedMaterialCount =
				LeafMaterialMatches.MatchedMaterialCount;
			if (!LeafMaterialMatches.bEnabled)
			{
				OutError = TEXT("MultiBillboard requires at least one Leaf Material Keyword.");
				return false;
			}
			if (LeafMaterialMatches.MatchedMaterialCount == 0)
			{
				OutError = TEXT("No source material instance or parent material name matched the configured Leaf Material Keywords.");
				return false;
			}

			TArray<UE::FoliageBaker::PlaneCover::FSourceTriangle>
				LeafTriangles;
			TArray<UE::FoliageBaker::PlaneCover::FSourceTriangle>
				FixedFrameWPOLeafTriangles;
			LeafTriangles.Reserve(OutData.Triangles.Num());
			FixedFrameWPOLeafTriangles.Reserve(
				OutData.FixedFrameWPOTriangles.Num());
			if (EditorSettings.bIncludeReducedTrunk)
			{
				OutData.RetainedTrunkTriangles.Reserve(
					OutData.FixedFrameWPOTriangles.Num());
			}
			check(
				OutData.Triangles.Num()
				== OutData.FixedFrameWPOTriangles.Num());
			for (int32 TriangleIndex = 0;
				TriangleIndex < OutData.Triangles.Num();
				++TriangleIndex)
			{
				const UE::FoliageBaker::PlaneCover::FSourceTriangle& Triangle =
					OutData.Triangles[TriangleIndex];
				if (LeafMaterialMatches.IsMatch(Triangle.MaterialIndex))
				{
					LeafTriangles.Add(Triangle);
					FixedFrameWPOLeafTriangles.Add(
						OutData.FixedFrameWPOTriangles[TriangleIndex]);
				}
				else
				{
					++OutData.TrunkLeafClassification.TrunkTriangleCount;
					if (EditorSettings.bIncludeReducedTrunk)
					{
						OutData.RetainedTrunkTriangles.Add(
							OutData.FixedFrameWPOTriangles[TriangleIndex]);
					}
				}
			}
			OutData.Triangles = MoveTemp(LeafTriangles);
			OutData.FixedFrameWPOTriangles =
				MoveTemp(FixedFrameWPOLeafTriangles);
			if (OutData.Triangles.IsEmpty())
			{
				OutError = TEXT("The matched leaf materials contain no bakeable triangles in the selected Source LOD.");
				return false;
			}
			OutData.TrunkLeafClassification.LeafTriangleCount = OutData.Triangles.Num();
		}
		else
		{
			OutData.TrunkLeafClassification = ClassifyTrianglesForTrunkLeafMask(
				StaticMesh,
				OutData.Triangles,
				EditorSettings.TrunkMaterialKeywords);
			check(
				OutData.Triangles.Num()
				== OutData.FixedFrameWPOTriangles.Num());
			for (int32 TriangleIndex = 0;
				TriangleIndex < OutData.Triangles.Num();
				++TriangleIndex)
			{
				OutData.FixedFrameWPOTriangles[TriangleIndex].bIsTrunk =
					OutData.Triangles[TriangleIndex].bIsTrunk;
			}
		}

		OutData.Settings = BuildSettingsForMesh(
			OutData.FixedFrameWPOTriangles,
			EditorSettings);
		OutData.ProxyResult.SourceTriangleCount = OutData.Triangles.Num();
		OutData.ProxyResult.CoveredTriangleCount = OutData.Triangles.Num();
		TArray<int32> AllTriangleIndices;
		AllTriangleIndices.Reserve(OutData.Triangles.Num());
		double SourceArea = 0.0;
		for (int32 TriangleIndex = 0; TriangleIndex < OutData.Triangles.Num(); ++TriangleIndex)
		{
			AllTriangleIndices.Add(TriangleIndex);
			SourceArea += OutData.Triangles[TriangleIndex].Area;
		}
		OutData.ProxyResult.SourceArea = SourceArea;
		OutData.ProxyResult.CoveredArea = SourceArea;

		// Capture Axis is a setting of Single Plane - One View only. Two Views
		// and MultiBillboard always capture from local +X, whatever value the
		// hidden setting still holds.
		const FVector PrimaryCaptureNormal =
			UsesSinglePlaneOneViewBillboard(EditorSettings)
				? ResolveSingleCaptureNormal(EditorSettings.SingleCaptureAxis)
				: FVector::ForwardVector;
		if (UsesMultiBillboard(EditorSettings))
		{
			const double PositionTolerance = FMath::Max(
				0.001,
				static_cast<double>(
					OutData.FixedFrameWPOBounds.SphereRadius)
					* 1.0e-6);
			const TArray<MultiBillboardLayout::FComponent> Components =
				MultiBillboardLayout::BuildConnectedLeafComponents(
					OutData.FixedFrameWPOTriangles,
					PositionTolerance);
			OutData.TrunkLeafClassification.LeafComponentCount = Components.Num();
			const TArray<MultiBillboardLayout::FCluster> Clusters =
				MultiBillboardLayout::ClusterLeafComponents(
					Components,
					EditorSettings.MultiBillboardClusterCount);
			if (Clusters.IsEmpty())
			{
				OutError = TEXT("MultiBillboard could not build any connected leaf clusters.");
				return false;
			}

			FVector AxisU = FVector::CrossProduct(FVector::UpVector, PrimaryCaptureNormal).GetSafeNormal();
			if (AxisU.IsNearlyZero())
			{
				AxisU = FVector::RightVector;
			}
			for (const MultiBillboardLayout::FCluster& Cluster : Clusters)
			{
				const TArray<MultiBillboardLayout::FLayer> Layers =
					MultiBillboardLayout::BuildClusterLayers(
						Components,
						Cluster,
						PrimaryCaptureNormal,
						EditorSettings.MultiBillboardsPerCluster);
				if (Layers.IsEmpty())
				{
					continue;
				}
				const int32 GeneratedClusterIndex =
					OutData.MultiBillboardClusterCenters.Add(Cluster.Center);
				for (const MultiBillboardLayout::FLayer& Layer : Layers)
				{
					UE::FoliageBaker::PlaneCover::FPlaneProxyInput& Plane =
						OutData.ProxyResult.Planes.AddDefaulted_GetRef();
					Plane.Normal = PrimaryCaptureNormal;
					Plane.Rho = Layer.Rho;
					Plane.Score = Layer.Area;
					Plane.CoveredArea = Layer.Area;
					Plane.TriangleIndices = Layer.TriangleIndices;
					Plane.bIsTrunkCard = false;
					Plane.bUseFixedPlaneFrame = true;
					Plane.FixedAxisU = AxisU;
					Plane.FixedAxisV = FVector::UpVector;
					OutData.MultiBillboardPlaneClusterIndices.Add(GeneratedClusterIndex);
				}
			}
			OutData.TrunkLeafClassification.GeneratedClusterCount =
				OutData.MultiBillboardClusterCenters.Num();
			OutData.TrunkLeafClassification.GeneratedBillboardCount =
				OutData.ProxyResult.Planes.Num();
			if (OutData.ProxyResult.Planes.IsEmpty())
			{
				OutError = TEXT("MultiBillboard could not generate any non-empty depth layers.");
				return false;
			}
			return true;
		}

		const int32 PlaneCount = EditorSettings.Mode == EFoliageBakerCardMode::Billboard
			? (UsesSinglePlaneTwoViewsBillboard(EditorSettings) ? 2 : 1)
			: FMath::Clamp(EditorSettings.CrossCardPlaneCount, 2, 5);
		for (int32 PlaneIndex = 0; PlaneIndex < PlaneCount; ++PlaneIndex)
		{
			// Cross planes bake both sides, so their unique physical directions span 180 degrees.
			const double CrossCaptureAngle = static_cast<double>(PlaneIndex) * UE_DOUBLE_PI
				/ static_cast<double>(PlaneCount);
			const FVector Normal = EditorSettings.Mode == EFoliageBakerCardMode::Billboard
				? PlaneIndex == 0
					? PrimaryCaptureNormal
					: RotateHorizontalNormal90Degrees(PrimaryCaptureNormal)
				: FVector(
					FMath::Cos(CrossCaptureAngle),
					FMath::Sin(CrossCaptureAngle),
					0.0);
			FVector AxisU = FVector::CrossProduct(FVector::UpVector, Normal).GetSafeNormal();
			if (AxisU.IsNearlyZero())
			{
				AxisU = FVector::RightVector;
			}

			UE::FoliageBaker::PlaneCover::FPlaneProxyInput& Plane = OutData.ProxyResult.Planes.AddDefaulted_GetRef();
			Plane.Normal = Normal;
			Plane.Rho = 0.0;
			Plane.Score = SourceArea;
			Plane.CoveredArea = SourceArea;
			Plane.TriangleIndices = AllTriangleIndices;
			Plane.bIsTrunkCard = true;
			Plane.bUseFixedPlaneFrame = true;
			Plane.FixedAxisU = AxisU;
			Plane.FixedAxisV = FVector::UpVector;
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

	bool AppendReducedMultiBillboardTrunk(
		const UStaticMesh& StaticMesh,
		const UFoliageBakerCardsSettings& EditorSettings,
		const FProxyPlaneCoverBuildData& CoverData,
		UMaterialInterface& ProxyMaterial,
		FProxyMeshBuildData& MeshData,
		FString& OutError)
	{
		if (!UsesMultiBillboard(EditorSettings)
			|| !EditorSettings.bIncludeReducedTrunk
			|| CoverData.RetainedTrunkTriangles.IsEmpty())
		{
			return true;
		}

		CardGeometry::FRetainedTrunkResult TrunkResult;
		if (!CardGeometry::AppendReducedTrunk(
			StaticMesh,
			CoverData.RetainedTrunkTriangles,
			EditorSettings.TrunkTrianglePercentage,
			ProxyMaterial,
			MeshData.OutputMeshDescription,
			TrunkResult,
			OutError))
		{
			return false;
		}
		MeshData.AdditionalMaterialSlots = MoveTemp(TrunkResult.MaterialSlots);
		MeshData.OriginalTrunkTriangleCount = TrunkResult.OriginalTriangleCount;
		MeshData.ReducedTrunkTriangleCount = TrunkResult.ReducedTriangleCount;
		MeshData.RetainedTrunkUVChannelCount = TrunkResult.UVChannelCount;
		return true;
	}

	bool BuildSinglePlaneTwoViewsOutputMesh(
		const UFoliageBakerCardsSettings& EditorSettings,
		const UE::FoliageBaker::PlaneCover::FPlaneProxySettings& PlaneSettings,
		FProxyMeshBuildData& MeshData,
		FString& OutError)
	{
		if (!UsesSinglePlaneTwoViewsBillboard(EditorSettings))
		{
			return true;
		}
		return CardGeometry::BuildSinglePlaneTwoViewsOutput(
			PlaneSettings,
			MeshData,
			MeshData.OutputMeshDescription,
			MeshData.OutputStats,
			OutError);
	}

	bool BuildMultiBillboardOutputMesh(
		const UFoliageBakerCardsSettings& EditorSettings,
		const FProxyPlaneCoverBuildData& CoverData,
		const TArray<int32>& PlaneGroupIndices,
		const UE::FoliageBaker::PlaneCover::FPlaneProxySettings& PlaneSettings,
		FProxyMeshBuildData& MeshData,
		FString& OutError)
	{
		if (!UsesMultiBillboard(EditorSettings))
		{
			return true;
		}
		return CardGeometry::BuildMultiBillboardOutput(
			PlaneGroupIndices,
			CoverData.MultiBillboardClusterCenters,
			PlaneSettings,
			MeshData,
			MeshData.OutputMeshDescription,
			MeshData.OutputStats,
			OutError);
	}

	bool PrepareProxyCaptureGeometry(
		const UFoliageBakerCardsSettings& EditorSettings,
		const FProxyPlaneCoverBuildData& CoverData,
		FProxyMeshBuildData& MeshData,
		FString& OutError)
	{
		MeshData.MultiBillboardPlaneGroupIndices.Reset();
		if (UsesMultiBillboard(EditorSettings))
		{
			if (!ResolveMultiBillboardPlaneGroups(
					CoverData,
					MeshData,
					MeshData.MultiBillboardPlaneGroupIndices,
					OutError))
			{
				return false;
			}
			if (!UE::FoliageBaker::PlaneCover::ApplyGroupedPlaneProxyBoundsAndRebuildMeshDescription(
					MeshData.PlaneInfos,
					MeshData.MultiBillboardPlaneGroupIndices,
					CoverData.Settings,
					MeshData.MeshDescription,
					MeshData.Stats,
					OutError))
			{
				return false;
			}
		}

		if (UsesSinglePlaneTwoViewsBillboard(EditorSettings)
			&& !UE::FoliageBaker::PlaneCover::ApplySharedPlaneProxyBoundsAndRebuildMeshDescription(
				MeshData.PlaneInfos,
				CoverData.Settings,
				MeshData.MeshDescription,
				MeshData.Stats,
				OutError))
		{
			return false;
		}
		return true;
	}

	bool BakeProxyAtlasData(
		const UStaticMesh& StaticMesh,
		const UFoliageBakerCardsSettings& EditorSettings,
		const FProxyPlaneCoverBuildData& CoverData,
		FProxyMeshBuildData& MeshData,
		FProxyAtlasBuildData& OutData,
		FString& OutError)
	{
		OutData.OutputSelection = BuildAtlasOutputSelection(EditorSettings);
		if (!OutData.OutputSelection.HasAnyOutput() && !EditorSettings.bBakePRTShadowTex)
		{
			OutError = TEXT("No atlas outputs selected. Enable BaseColor/AlphaMask, Normal/Mask/Depth, or PRTShadowTex.");
			return false;
		}
		const auto MakeAtlasInputs = [&StaticMesh, &CoverData, &MeshData]()
		{
			return ProjectedAtlasBake::FInputs(
				StaticMesh,
				CoverData.SourceLODBounds,
				CoverData.FixedFrameWPOBounds,
				CoverData.Triangles,
				CoverData.BakeMaterialOverrides,
				MeshData.PlaneInfos,
				MeshData.Stats,
				CoverData.Settings);
		};

		int32 AlphaAwareCroppedPlaneCount = 0;
		const int32 EffectiveAlphaCropGuardPixels =
			CoverData.Settings.AlphaAwareTileCropGuardPixels;
		if (CoverData.Settings.bEnableAlphaAwareTileCrop && !MeshData.PlaneInfos.IsEmpty())
		{
			constexpr uint8 AlphaCropThreshold = 1;
			FAtlasOutputSelection CropOutputSelection;
			CropOutputSelection.bColorAtlas = true;
			CropOutputSelection.bNormalAtlas = false;

			TArray<UE::FoliageBaker::PlaneCover::FPlaneProxyTileCrop> TileCrops;
			if (CoverData.Settings.TextureResolutionMode
				== EFoliageBakerTextureResolutionMode::AutoWorldTexelSize)
			{
				const ProjectedAtlasBake::FInputs CropInputs = MakeAtlasInputs();
				const UE::FoliageBaker::ProjectedAtlasBake::FPolicy CropPolicy =
					BuildCardAtlasPolicy(
						CropOutputSelection,
						StoresNormalsInCaptureFrame(EditorSettings));
				UE::FoliageBaker::ProjectedAtlasBake::FTargetDensityAlphaCropStats
					TargetDensityCropStats;
				if (!UE::FoliageBaker::ProjectedAtlasBake::BuildTargetDensityAlphaAwareTileCrops(
						CropInputs,
						CropPolicy,
						EffectiveAlphaCropGuardPixels,
						AlphaCropThreshold,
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
						LogFoliageBakerCards,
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
				ProjectedAtlasBake::FResult CropResult;
				if (!ProjectedAtlasBake::Bake(
						MakeAtlasInputs(),
						BuildCardAtlasPolicy(CropOutputSelection, StoresNormalsInCaptureFrame(EditorSettings)),
						CropResult,
						OutError))
				{
					return false;
				}
				AlphaAwareCroppedPlaneCount =
					UE::FoliageBaker::Atlas::BuildAlphaAwareTileCrops(
						CropResult.ColorAtlasPixels,
						CropResult.Stats.Width,
						CropResult.Stats.Height,
						MeshData.PlaneInfos,
						EffectiveAlphaCropGuardPixels,
						AlphaCropThreshold,
						TileCrops);
			}
			if (UsesSinglePlaneTwoViewsBillboard(EditorSettings))
			{
				AlphaAwareCroppedPlaneCount =
					CardAtlas::MergeTwoViewTileCrops(TileCrops);
			}
			else if (UsesMultiBillboard(EditorSettings))
			{
				AlphaAwareCroppedPlaneCount = CardAtlas::MergeGroupedTileCrops(
					TileCrops,
					MeshData.MultiBillboardPlaneGroupIndices);
			}

			if (AlphaAwareCroppedPlaneCount > 0)
			{
				if (!UE::FoliageBaker::PlaneCover::ApplyPlaneProxyTileCropsAndRebuildMeshDescription(
					MeshData.PlaneInfos,
					TileCrops,
					CoverData.Settings,
					MeshData.MeshDescription,
					MeshData.Stats,
					OutError,
					UsesSinglePlaneTwoViewsBillboard(EditorSettings)))
				{
					return false;
				}
			}
		}

		ProjectedAtlasBake::FPolicy AtlasPolicy = BuildCardAtlasPolicy(
			OutData.OutputSelection, StoresNormalsInCaptureFrame(EditorSettings));
		PRTShadow::FBaker ShadowBaker;
		if (EditorSettings.bBakePRTShadowTex)
		{
			if (!ShadowBaker.CaptureShadowMaps(
					StaticMesh, CoverData.SourceLODBounds, CoverData.FixedFrameWPOBounds,
					CoverData.Triangles, CoverData.FixedFrameWPOTriangles, CoverData.BakeMaterialOverrides,
					OutError))
			{
				return false;
			}
			AtlasPolicy.PRTShadow.Emplace(ProjectedAtlasBake::FPRTShadowOutput{
				ShadowBaker, EditorSettings.Mode == EFoliageBakerCardMode::Billboard});
		}

		ProjectedAtlasBake::FResult AtlasResult;
		if (!ProjectedAtlasBake::Bake(MakeAtlasInputs(), AtlasPolicy, AtlasResult, OutError))
		{
			return false;
		}
		OutData.AtlasPixels = MoveTemp(AtlasResult.ColorAtlasPixels);
		OutData.NormalAtlasPixels = MoveTemp(AtlasResult.NormalPixels);
		OutData.PRTShadowPixels = MoveTemp(AtlasResult.PRTShadowPixels);
		OutData.AtlasStats = MoveTemp(AtlasResult.Stats);
		OutData.AtlasStats.AlphaAwareCroppedPlanes = AlphaAwareCroppedPlaneCount;
		OutData.AtlasStats.AlphaAwareTileCropGuardPixels = CoverData.Settings.bEnableAlphaAwareTileCrop
			? EffectiveAlphaCropGuardPixels
			: 0;
		if (!CardAtlas::CropToUsedSpace(
				MeshData,
				OutData.AtlasPixels,
				OutData.NormalAtlasPixels,
				OutData.PRTShadowPixels,
				OutData.AtlasStats,
				EditorSettings.bTrimUnusedAtlasSpace
					? CardAtlas::EOuterCropMode::TightBlockAligned
					: CardAtlas::EOuterCropMode::PowerOfTwoUsedBounds,
				OutError))
		{
			return false;
		}
		return true;
	}

	bool FinalizeProxyRuntimeGeometry(
		const UFoliageBakerCardsSettings& EditorSettings,
		const FProxyPlaneCoverBuildData& CoverData,
		FProxyMeshBuildData& MeshData,
		FString& OutError)
	{
		MeshData.OutputMeshDescription = MeshData.MeshDescription;
		MeshData.OutputStats = MeshData.Stats;
		if (!BuildSinglePlaneTwoViewsOutputMesh(
				EditorSettings,
				CoverData.Settings,
				MeshData,
				OutError))
		{
			return false;
		}
		return BuildMultiBillboardOutputMesh(
			EditorSettings,
			CoverData,
			MeshData.MultiBillboardPlaneGroupIndices,
			CoverData.Settings,
			MeshData,
			OutError);
	}

	bool BuildProxyMaterialRecipe(
		const UFoliageBakerCardsSettings& EditorSettings,
		const FProxyPlaneCoverBuildData& CoverData,
		const FProxyAtlasBuildData& AtlasData,
		FProxyMaterialRecipe& OutRecipe,
		FString& OutError)
	{
		OutRecipe = FProxyMaterialRecipe();
		if (AtlasData.OutputSelection.bMaterialScalarAverages)
		{
			if (!UE::FoliageBaker::MaterialResolver::ResolveTrunkLeafMaterialScalarParameters(
					AtlasData.AtlasStats.MaterialAverages,
					UE::FoliageBaker::ProxyAssets::GetTrunkLeafParameterNames(
						EditorSettings),
					OutRecipe.ScalarParameterValues,
					OutError))
			{
				return false;
			}
		}

		// Match the local-space depth half extent used by the tile projection.
		OutRecipe.ScalarParameterValues.Add({
			EditorSettings.DepthBoundsScaleParameterName,
			static_cast<float>(FMath::Max(
				static_cast<double>(CoverData.FixedFrameWPOBounds.SphereRadius),
				UE_DOUBLE_SMALL_NUMBER))
		});
		const FVector& DepthBoundsCenter = CoverData.FixedFrameWPOBounds.Origin;
		OutRecipe.VectorParameterValues.Add({
			EditorSettings.DepthBoundsCenterParameterName,
			FLinearColor(
				static_cast<float>(DepthBoundsCenter.X),
				static_cast<float>(DepthBoundsCenter.Y),
				static_cast<float>(DepthBoundsCenter.Z),
				0.0f)
		});

		if (EditorSettings.Mode == EFoliageBakerCardMode::CrossCards)
		{
			OutRecipe.TwoSidedOverride = false;
		}
		else if (UsesMultiBillboard(EditorSettings))
		{
			OutRecipe.TwoSidedOverride = true;
		}
		return true;
	}

	bool CreateProxyMaterialAssets(
		const UStaticMesh& StaticMesh,
		UMaterialInstanceConstant& TemplateMaterialInstance,
		const UFoliageBakerCardsSettings& EditorSettings,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const FProxyMeshBuildData& MeshData,
		const FProxyAtlasBuildData& AtlasData,
		const FProxyMaterialRecipe& MaterialRecipe,
		const FFoliageBakerGeneratedAssetOutputFolders& OutputFolders,
		const FFoliageBakerExistingAssetDecision& AssetDecision,
		FProxyMaterialAssetData& OutAssets,
		FString& OutError)
	{
		if (AtlasData.OutputSelection.bColorAtlas)
		{
			OutAssets.AtlasTexture =
				UE::FoliageBaker::ProxyAssets::CreateColorPlaneAtlasTexture(
					StaticMesh,
					AssetTransaction,
					EditorSettings,
					OutputFolders,
					AssetDecision,
					EditorSettings.bPreserveAlphaMaskValues
						? EditorSettings.MipMaskCoverageThreshold
						: 0.0f,
					AtlasData.AtlasPixels,
					FIntPoint(
						AtlasData.AtlasStats.Width,
						AtlasData.AtlasStats.Height),
					MeshData.PlaneInfos,
					OutError);
			if (!OutAssets.AtlasTexture)
			{
				return false;
			}
		}

		if (AtlasData.OutputSelection.bNormalAtlas)
		{
			OutAssets.NormalAtlasTexture =
				UE::FoliageBaker::ProxyAssets::CreateNormalPlaneAtlasTexture(
					StaticMesh,
					AssetTransaction,
					EditorSettings,
					OutputFolders,
					AssetDecision,
					AtlasData.NormalAtlasPixels,
					FIntPoint(
						AtlasData.AtlasStats.Width,
						AtlasData.AtlasStats.Height),
					MeshData.PlaneInfos,
					OutError);
			if (!OutAssets.NormalAtlasTexture)
			{
				return false;
			}
		}

		if (EditorSettings.bBakePRTShadowTex)
		{
			const FIntPoint SourceSize(AtlasData.AtlasStats.Width, AtlasData.AtlasStats.Height);
			const FIntPoint TextureSize = PRTShadow::GetCardAtlasSize(SourceSize, MeshData.PlaneInfos);
			FFoliageBakerTextureAssetParams TextureParams =
				UE::FoliageBaker::ProxyAssets::MakeTextureAssetParams(
					EditorSettings,
					OutputFolders,
					AssetDecision,
					EditorSettings.PRTShadowTextureSuffix);
			TextureParams.Width = TextureSize.X;
			TextureParams.Height = TextureSize.Y;
			OutAssets.PRTShadowTexture = PRTShadow::CreateAtlasTextureAsset(
				StaticMesh, AssetTransaction, MoveTemp(TextureParams), AtlasData.PRTShadowPixels,
				SourceSize, MeshData.PlaneInfos, OutError);
			if (!OutAssets.PRTShadowTexture)
			{
				return false;
			}
		}

		FFoliageBakerMaterialInstanceAssetParams MaterialParams =
			UE::FoliageBaker::ProxyAssets::MakeMaterialInstanceAssetParams(
				EditorSettings,
				OutputFolders,
				AssetDecision);
		if (!UsesMultiBillboard(EditorSettings))
		{
			MaterialParams.PRTShadowTexture.Emplace(OutAssets.PRTShadowTexture);
		}
		MaterialParams.ScalarParameterValues = MaterialRecipe.ScalarParameterValues;
		MaterialParams.VectorParameterValues = MaterialRecipe.VectorParameterValues;
		MaterialParams.TwoSidedOverride = MaterialRecipe.TwoSidedOverride;
		OutAssets.Material = FFoliageBakerAssetBuilder::CreateMaterialInstanceAsset(
			StaticMesh,
			AssetTransaction,
			MaterialParams,
			TemplateMaterialInstance,
			OutAssets.AtlasTexture,
			OutAssets.NormalAtlasTexture,
			OutError);
		return OutAssets.Material != nullptr;
	}

	bool CreateProxyMeshAssetBundle(
		UStaticMesh& StaticMesh,
		const FFoliageBakerSourceLODAssetParams& SourceLODAssetParams,
		const FString& SeparateMeshAssetSuffix,
		const FFoliageBakerMeshOutputSelection& MeshOutputSelection,
		const FFoliageBakerExistingAssetDecision& AssetDecision,
		FFoliageBakerAssetTransaction& AssetTransaction,
		const FProxyMeshBuildData& MeshData,
		const FProxyMaterialAssetData& MaterialAssets,
		FProxyAssetBuildResult& OutResult,
		FString& OutError)
	{
		OutResult.MeshOutputMode = MeshOutputSelection.OutputMode;
		const int32 AvailableUVChannelCount =
			FStaticMeshConstAttributes(MeshData.OutputMeshDescription)
				.GetVertexInstanceUVs()
				.GetNumChannels();
		const int32 OutputUVChannelCount = FMath::Clamp(
			FMath::Max(
				SourceLODAssetParams.DesiredUVChannelCount,
				MeshData.RetainedTrunkUVChannelCount),
			1,
			UE::FoliageBaker::PlaneCover::MaxSourceMeshUVChannels);
		if (AvailableUVChannelCount < OutputUVChannelCount)
		{
			OutError = FString::Printf(
				TEXT("Generated card mesh contains %d UV channels, but %d are required by its runtime payload and retained trunk."),
				AvailableUVChannelCount,
				OutputUVChannelCount);
			return false;
		}

		if (MeshOutputSelection.OutputMode == EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset)
		{
			FFoliageBakerStaticMeshAssetParams MeshParams;
			MeshParams.AssetNameSuffix = SeparateMeshAssetSuffix;
			MeshParams.ExistingAssetPolicy =
				AssetDecision.ExistingAssetPolicy;
			MeshParams.AssetNameVersion = AssetDecision.AssetNameVersion;
			MeshParams.DesiredUVChannelCount = OutputUVChannelCount;
			MeshParams.AdditionalMaterialSlots = MeshData.AdditionalMaterialSlots;
			OutResult.ProxyMesh = FFoliageBakerAssetBuilder::CreateStaticMeshAsset(
				StaticMesh,
				AssetTransaction,
				MeshParams,
				MeshData.OutputMeshDescription,
				*MaterialAssets.Material,
				OutError);
			if (!OutResult.ProxyMesh)
			{
				return false;
			}
		}
		else
		{
			int32 InstalledLODIndex = INDEX_NONE;
			FFoliageBakerSourceLODAssetParams LODParams = SourceLODAssetParams;
			LODParams.DesiredUVChannelCount = OutputUVChannelCount;
			LODParams.AdditionalMaterialSlots = MeshData.AdditionalMaterialSlots;
			if (!FFoliageBakerAssetBuilder::InstallMeshDescriptionAsSourceMeshLOD(
				StaticMesh,
				AssetTransaction,
				LODParams,
				MeshData.OutputMeshDescription,
				*MaterialAssets.Material,
				InstalledLODIndex,
				OutError))
			{
				return false;
			}

			OutResult.ProxyMesh.Reset(&StaticMesh);
			OutResult.SourceMeshLODIndex = InstalledLODIndex;
		}

		OutResult.AtlasTexture = MaterialAssets.AtlasTexture;
		OutResult.NormalAtlasTexture = MaterialAssets.NormalAtlasTexture;
		OutResult.PRTShadowTexture = MaterialAssets.PRTShadowTexture;
		OutResult.Material = MaterialAssets.Material;
		return true;
	}

	FString BuildProxySuccessReport(
		const UStaticMesh& StaticMesh,
		const UMaterialInstanceConstant& MaterialTemplate,
		const UFoliageBakerCardsSettings& Request,
		const FProxyPlaneCoverBuildData& CoverData,
		const FProxyMeshBuildData& MeshData,
		const FProxyAtlasBuildData& AtlasData,
		const FProxyMaterialAssetData& MaterialAssets,
		const FProxyAssetBuildResult& AssetResult)
	{
		const FString AtlasUVDetails = UsesSinglePlaneTwoViewsBillboard(Request)
			? TEXT("UV0 stores the primary baked tile; UV1 stores the +90-degree baked tile; UV2.xy stores the primary local capture direction")
			: UsesMultiBillboard(Request)
				? TEXT("UV0 stores each depth layer's baked tile; UV1.xy stores the vertex U/V offset from the shared cluster center and UV2.x stores the signed layer-depth offset in centimeters")
				: Request.Mode == EFoliageBakerCardMode::Billboard
					? TEXT("UV0 stores the single baked tile")
					: TEXT("each physical face stores its own front/back tile in UV0; generated mesh keeps one UV channel");
		const FString WindingDetails = UsesSinglePlaneTwoViewsBillboard(Request)
			? TEXT("one quad in the primary capture frame; the dedicated material owns camera-facing rotation and UV0/UV1 view selection or blending")
			: UsesMultiBillboard(Request)
				? TEXT("multiple parallel two-sided quads per spatial leaf cluster; the material rotates every layer stack around its reconstructed shared cluster center")
				: Request.Mode == EFoliageBakerCardMode::CrossCards
					? TEXT("opposed UE front-face orders with opposed source-facing normals")
					: TEXT("reversed UE front-face order with source-facing normals");
		const TCHAR* FeatureName = Request.Mode == EFoliageBakerCardMode::CrossCards
			? TEXT("Cross Cards")
			: UsesMultiBillboard(Request)
				? TEXT("MultiBillboard")
				: UsesSinglePlaneTwoViewsBillboard(Request)
					? TEXT("Single Plane - Two Views Billboard")
					: TEXT("Single Plane - One View Billboard");
		const TCHAR* CaptureDetails = Request.Mode == EFoliageBakerCardMode::CrossCards
			? TEXT("equally spaced over 180 degrees, front and back baked")
			: UsesMultiBillboard(Request)
				? TEXT("connected leaf components clustered in source-local 3D space, then split into parallel fixed-axis depth layers inside every cluster")
				: UsesSinglePlaneTwoViewsBillboard(Request)
					? TEXT("local +X plus a second local horizontal axis rotated +90 degrees, one baked side per view")
					: TEXT("one selected axis, one baked side");

		const FString ClassificationDetails = UsesMultiBillboard(Request)
			? FString::Printf(
				TEXT("leaf selection: material/parent keyword rule, matched materials=%d, leaf triangles=%d, non-leaf triangles=%d, connected components=%d, generated clusters=%d, generated billboards=%d"),
				CoverData.TrunkLeafClassification.MatchedMaterialCount,
				CoverData.TrunkLeafClassification.LeafTriangleCount,
				CoverData.TrunkLeafClassification.TrunkTriangleCount,
				CoverData.TrunkLeafClassification.LeafComponentCount,
				CoverData.TrunkLeafClassification.GeneratedClusterCount,
				CoverData.TrunkLeafClassification.GeneratedBillboardCount)
			: FString::Printf(
				TEXT("trunk/leaf classification: shared material/parent keyword rule, matched materials=%d, trunk triangles=%d"),
				CoverData.TrunkLeafClassification.MatchedMaterialCount,
				CoverData.TrunkLeafClassification.TrunkTriangleCount);
		const FString BaseAtlasPath = MaterialAssets.AtlasTexture
			? MaterialAssets.AtlasTexture->GetPathName()
			: TEXT("disabled");
		const FString NormalAtlasPath = MaterialAssets.NormalAtlasTexture
			? MaterialAssets.NormalAtlasTexture->GetPathName()
			: TEXT("disabled");
		const FString MeshOutputDetails = AssetResult.MeshOutputMode == EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset
			? FString::Printf(TEXT("%s: %s"), UE::FoliageBaker::GetMeshOutputModeText(AssetResult.MeshOutputMode), *AssetResult.ProxyMesh->GetPathName())
			: FString::Printf(TEXT("%s %d on %s"), UE::FoliageBaker::GetMeshOutputModeText(AssetResult.MeshOutputMode), AssetResult.SourceMeshLODIndex, *AssetResult.ProxyMesh->GetPathName());
		const TCHAR* MeshBuildPathDetails = AssetResult.MeshOutputMode == EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset
			? TEXT("BuildFromMeshDescriptions full build path")
			: TEXT("source StaticMesh LOD MeshDescription commit");
		const FString MaterialParameterDetails = FString::Printf(
			TEXT("BaseColor/AlphaMask=%s, Normal/Mask/Depth=%s"),
			*Request.ColorAtlasTextureParameterName.ToString(),
			*Request.NormalMaskDepthTextureParameterName.ToString());
		const FString MaterialScalarDetails =
			UE::FoliageBaker::MaterialResolver::BuildTrunkLeafMaterialAveragesReport(
				AtlasData.AtlasStats.MaterialAverages,
				UE::FoliageBaker::ProxyAssets::GetTrunkLeafParameterNames(Request));
		const double MinimumActualTexelsPerMeter =
			UE::FoliageBaker::TextureResolution::
				WorldTexelSizeCmToTexelsPerMeter(
					MeshData.OutputStats.MaximumWorldTexelSizeCm);
		const double MaximumActualTexelsPerMeter =
			UE::FoliageBaker::TextureResolution::
				WorldTexelSizeCmToTexelsPerMeter(
					MeshData.OutputStats.MinimumWorldTexelSizeCm);
		const FString ResolutionDetails =
			Request.TextureResolutionMode
				== EFoliageBakerTextureResolutionMode::AutoWorldTexelSize
			? FString::Printf(
				TEXT("auto texels per meter, target=%.2f texels/m, actual range=%.2f-%.2f texels/m%s"),
				Request.TargetTexelsPerMeter,
				MinimumActualTexelsPerMeter,
				MaximumActualTexelsPerMeter,
				MinimumActualTexelsPerMeter
						< Request.TargetTexelsPerMeter / 1.001
					? TEXT(", maximum atlas reached")
					: TEXT(""))
			: FString::Printf(
				TEXT("manual atlas resolution, actual range=%.2f-%.2f texels/m"),
				MinimumActualTexelsPerMeter,
				MaximumActualTexelsPerMeter);
		const TCHAR* AlphaCropDetails =
			Request.TextureResolutionMode
				== EFoliageBakerTextureResolutionMode::AutoWorldTexelSize
			? TEXT("target-density per-plane prepass before packing; front/back and grouped-view bounds are conservatively merged when present")
			: TEXT("packed-atlas prepass before repacking; front/back and grouped-view bounds are conservatively merged when present");

		FFoliageBakerBakeReport Report(StaticMesh.GetName());
		Report.Add(
			TEXT("source LOD"),
			FString::Printf(
				TEXT("%d, selected-LOD bounds radius: %.3f cm"),
				CoverData.SourceLODIndex,
				CoverData.FixedFrameWPOBounds.SphereRadius));
		Report.Add(
			TEXT("feature"),
			FString::Printf(
				TEXT("%s, capture=%s, selected-LOD projected bounds, per-plane alpha crop"),
				FeatureName,
				CaptureDetails));
		Report.AddLine(ClassificationDetails);
		if (Request.Mode == EFoliageBakerCardMode::CrossCards)
		{
			Report.Add(
				TEXT("cross face mode"),
				TEXT("separate one-sided front/back quads, generated material Two Sided=false"));
		}
		if (!AtlasData.AtlasStats.MaterialAlphaPolicyDetails.IsEmpty())
		{
			Report.AddLine(
				TEXT("alpha policy:")
					+ AtlasData.AtlasStats.MaterialAlphaPolicyDetails);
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
				MeshData.OutputStats.PlaneCount,
				MeshData.OutputStats.QuadCount,
				MeshData.OutputStats.TriangleCount));
		Report.Add(
			TEXT("atlas size"),
			FString::Printf(
				TEXT("%dx%d, largest tile=%d, tile fill=automatic nearest covered pixel, packed tile usage=%.1f%%, front tiles=%d, back tiles=%d, painted pixels=%d, alpha-cropped planes=%d, crop guard=%d px, rasterized refs=%d, masked refs=%d, shooting=%s, resolve=%s"),
				AtlasData.AtlasStats.Width,
				AtlasData.AtlasStats.Height,
				AtlasData.AtlasStats.TileResolution,
				AtlasData.AtlasStats.PackedTileUtilizationPercent,
				AtlasData.AtlasStats.FrontTileCount,
				AtlasData.AtlasStats.BackTileCount,
				AtlasData.AtlasStats.PaintedPixels,
				AtlasData.AtlasStats.AlphaAwareCroppedPlanes,
				AtlasData.AtlasStats.AlphaAwareTileCropGuardPixels,
				AtlasData.AtlasStats.RasterizedTriangleReferences,
				AtlasData.AtlasStats.MaskedMaterialBakeReferences,
				Request.Mode == EFoliageBakerCardMode::CrossCards
					? TEXT("dedicated fixed-angle orthographic capture, front and back per plane, all selected-LOD triangles after GPU Time=0 WPO")
					: UsesMultiBillboard(Request)
						? TEXT("dedicated fixed-axis orthographic capture per clustered leaf group, matched leaf triangles after GPU Time=0 WPO")
						: UsesSinglePlaneTwoViewsBillboard(Request)
							? TEXT("two dedicated fixed-axis orthographic captures separated by 90 degrees, all selected-LOD triangles after GPU Time=0 WPO")
							: TEXT("dedicated fixed-axis orthographic capture, all selected-LOD triangles after GPU Time=0 WPO"),
				UsesSinglePlaneTwoViewsBillboard(Request)
					? TEXT("one shared per-tile masked RDG depth winner supplies BaseColor, source object normal, and source triangle ID; each view normal is re-expressed in its capture Facing/Right/Up frame before atlas storage")
					: TEXT("one shared per-tile masked RDG depth winner supplies BaseColor, object normal, and source triangle ID; no CPU material-property fallback")));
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
				TEXT("%s, RG=octahedral %s, B=trunk 0.5 (128), leaf 1 (255), A=shared fixed-frame WPO bounds linear depth (near 1, far 0, uncovered 0.5)"),
				*NormalAtlasPath,
				StoresNormalsInCaptureFrame(Request)
					? TEXT("per-view capture-frame normal")
					: TEXT("object/local-space normal")));
		Report.Add(
			TEXT("material scalar averages"),
			MaterialScalarDetails);
		Report.Add(
			TEXT("atlas UVs"),
			AtlasUVDetails);
		Report.Add(
			TEXT("material instance"),
			FString::Printf(
				TEXT("%s (parent template: %s; texture parameters: %s)"),
				*MaterialAssets.Material->GetPathName(),
				*MaterialTemplate.GetPathName(),
				*MaterialParameterDetails));
		Report.Add(
			TEXT("normal bake input triangles"),
			FString::Printf(
				TEXT("%d / %d"),
				MeshData.OutputStats.SourceShadingNormalTriangleCount,
				MeshData.OutputStats.SourceTriangleCount));
		Report.Add(
			TEXT("proxy normal avg dot(plane, shading)"),
			FString::Printf(
				TEXT("%.3f, angle: %.1f deg"),
				MeshData.OutputStats.AveragePlaneToShadingNormalDot,
				MeshData.OutputStats.AveragePlaneToShadingNormalAngleDegrees));
		Report.Add(
			TEXT("proxy build"),
			FString::Printf(
				TEXT("%s, recompute normals/tangents off, collision off, lightmap UV generation off, distance fields on"),
				MeshBuildPathDetails));
		Report.Add(
			TEXT("proxy winding"),
			WindingDetails);
		if (UsesMultiBillboard(Request))
		{
			Report.Add(
				TEXT("retained trunk"),
				Request.bIncludeReducedTrunk
					? FString::Printf(
						TEXT("enabled, source triangles=%d, reduced triangles=%d, requested percentage=%.1f%%, material slots=%d, UV channels=%d, source UVs/materials preserved"),
						MeshData.OriginalTrunkTriangleCount,
						MeshData.ReducedTrunkTriangleCount,
						Request.TrunkTrianglePercentage * 100.0f,
						MeshData.AdditionalMaterialSlots.Num(),
						MeshData.RetainedTrunkUVChannelCount)
					: FString(TEXT("disabled")));
		}
		return Report.ToString();
	}

	class FCardBakePipeline final
	{
	public:
		FCardBakePipeline(
			UStaticMesh& InStaticMesh,
			UMaterialInstanceConstant& InMaterialTemplate,
			const UFoliageBakerCardsSettings& InSettings,
			const FFoliageBakerProxyPreflightResult& InPreflightResult)
			: StaticMesh(InStaticMesh)
			, MaterialTemplate(InMaterialTemplate)
			, Settings(InSettings)
			, PreflightResult(InPreflightResult)
		{
		}

		FProxyAssetBuildResult Run()
		{
			if (!BuildSourceStage())
			{
				return Fail();
			}
			if (!BuildGeometryStage())
			{
				return Fail();
			}

			if (!PrepareCaptureGeometryStage())
			{
				return Fail();
			}
			if (!BakeAtlasStage())
			{
				return Fail();
			}
			if (!BuildMaterialRecipeStage())
			{
				return Fail();
			}
			if (!FinalizeRuntimeGeometryStage())
			{
				return Fail();
			}
			if (!WriteMaterialAssetsStage())
			{
				return Fail();
			}
			if (!WriteMeshOutputStage())
			{
				return Fail();
			}

			AssetTransaction.Commit();
			Result.bSucceeded = true;
			Result.Report = BuildProxySuccessReport(
				StaticMesh,
				MaterialTemplate,
				Settings,
				Source,
				Geometry,
				Atlas,
				MaterialAssets,
				Result);
			UE_LOG(LogFoliageBakerCards, Display, TEXT("\n%s"), *Result.Report);
			return Result;
		}

	private:
		bool BuildSourceStage()
		{
			return BuildProxyPlaneCoverData(StaticMesh, Settings, Source, Error);
		}

		bool BuildGeometryStage()
		{
			return BuildProxyMeshData(Source, Geometry, Error);
		}

		bool PrepareCaptureGeometryStage()
		{
			return PrepareProxyCaptureGeometry(Settings, Source, Geometry, Error);
		}

		bool BakeAtlasStage()
		{
			return BakeProxyAtlasData(
				StaticMesh,
				Settings,
				Source,
				Geometry,
				Atlas,
				Error);
		}

		bool BuildMaterialRecipeStage()
		{
			return BuildProxyMaterialRecipe(Settings, Source, Atlas, MaterialRecipe, Error);
		}

		bool FinalizeRuntimeGeometryStage()
		{
			return FinalizeProxyRuntimeGeometry(Settings, Source, Geometry, Error);
		}

		bool WriteMaterialAssetsStage()
		{
			return CreateProxyMaterialAssets(
				StaticMesh,
				MaterialTemplate,
				Settings,
				AssetTransaction,
				Geometry,
				Atlas,
				MaterialRecipe,
				PreflightResult.OutputFolders,
				PreflightResult.ExistingAssetDecision,
				MaterialAssets,
				Error);
		}

		bool WriteMeshOutputStage()
		{
			if (!AppendReducedMultiBillboardTrunk(
					StaticMesh,
					Settings,
					Source,
					*MaterialAssets.Material,
					Geometry,
					Error))
			{
				return false;
			}

			return CreateProxyMeshAssetBundle(
				StaticMesh,
				PreflightResult.SourceLODAssetParams,
				PreflightResult.SeparateMeshAssetSuffix,
				PreflightResult.MeshOutputSelection,
				PreflightResult.ExistingAssetDecision,
				AssetTransaction,
				Geometry,
				MaterialAssets,
				Result,
				Error);
		}

		FProxyAssetBuildResult Fail() const
		{
			return MakeProxyBuildFailure(StaticMesh, Error);
		}

		UStaticMesh& StaticMesh;
		UMaterialInstanceConstant& MaterialTemplate;
		const UFoliageBakerCardsSettings& Settings;
		const FFoliageBakerProxyPreflightResult& PreflightResult;
		FString Error;
		FProxyPlaneCoverBuildData Source;
		FProxyMeshBuildData Geometry;
		FProxyAtlasBuildData Atlas;
		FProxyMaterialRecipe MaterialRecipe;
		FProxyMaterialAssetData MaterialAssets;
		FFoliageBakerAssetTransaction AssetTransaction;
		FProxyAssetBuildResult Result;
	};

	void AppendCardCreatedAssets(
		const FProxyAssetBuildResult& BuildResult,
		TArray<TStrongObjectPtr<UObject>>& OutCreatedAssets)
	{
		if (BuildResult.MeshOutputMode == EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset && BuildResult.ProxyMesh)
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
		if (BuildResult.PRTShadowTexture)
		{
			OutCreatedAssets.Add(BuildResult.PRTShadowTexture);
		}
		if (BuildResult.Material)
		{
			OutCreatedAssets.Add(BuildResult.Material);
		}
	}

	bool ValidateCardBakeRequest(
		const UStaticMesh& SourceStaticMesh,
		const UFoliageBakerCardsSettings& Request,
		FString& OutFailureReport)
	{
		auto Fail = [&OutFailureReport, &SourceStaticMesh](const FString& Message)
		{
			OutFailureReport = FFoliageBakerBakeReport::MakeFailure(SourceStaticMesh.GetName(), Message);
			return false;
		};
		if (!Request.bBakeBaseColorAlphaMask
			&& !Request.bBakeNormalMaskDepth
			&& !Request.bBakePRTShadowTex)
		{
			return Fail(TEXT("no texture output is enabled."));
		}

		TSet<FName> UsedTextureParameterNames;
		auto ValidateTextureParameterName = [&Fail, &UsedTextureParameterNames](const bool bEnabled,
			const FName ParameterName,
			const TCHAR* OutputLabel) -> bool
		{
			if (!bEnabled)
			{
				return true;
			}
			if (ParameterName.IsNone())
			{
				return Fail(FString::Printf(
					TEXT("%s output is enabled, but its Material texture parameter name is None."),
					OutputLabel));
			}
			if (UsedTextureParameterNames.Contains(ParameterName))
			{
				return Fail(FString::Printf(
					TEXT("Material texture parameter '%s' is assigned to more than one enabled output."),
					*ParameterName.ToString()));
			}
			UsedTextureParameterNames.Add(ParameterName);
			return true;
		};
		if (!ValidateTextureParameterName(
				Request.bBakeBaseColorAlphaMask,
				Request.ColorAtlasTextureParameterName,
				TEXT("BaseColor/AlphaMask"))
			|| !ValidateTextureParameterName(
				Request.bBakeNormalMaskDepth,
				Request.NormalMaskDepthTextureParameterName,
				TEXT("Normal/Mask/Depth")))
		{
			return false;
		}
		if (Request.TextureAtlasResolution
				< UE::FoliageBaker::TextureResolution::MinimumSupportedAtlasResolution
			|| Request.TextureAtlasResolution
				> UE::FoliageBaker::TextureResolution::MaximumSupportedAtlasResolution)
		{
			return Fail(TEXT("texture resolution must be between 64 and 4096."));
		}
		if (Request.TextureResolutionMode
				== EFoliageBakerTextureResolutionMode::AutoWorldTexelSize
			&& (!FMath::IsFinite(Request.TargetTexelsPerMeter)
				|| Request.TargetTexelsPerMeter <= 0.0))
		{
			return Fail(TEXT("target texels per meter must be greater than zero."));
		}
		if (Request.TextureResolutionMode
				== EFoliageBakerTextureResolutionMode::AutoWorldTexelSize
			&& (Request.MinimumTextureAtlasResolution
					< UE::FoliageBaker::TextureResolution::MinimumSupportedAtlasResolution
				|| Request.MinimumTextureAtlasResolution
					> UE::FoliageBaker::TextureResolution::MaximumSupportedAtlasResolution))
		{
			return Fail(TEXT("minimum texture resolution must be between 64 and 4096."));
		}
		return true;
	}

	// Brings numeric settings into the ranges the bake supports. The panel
	// clamps the same ranges; values read from a config file are not clamped.
	void ClampCardBakeSettings(UFoliageBakerCardsSettings& Settings)
	{
		Settings.CrossCardPlaneCount = FMath::Clamp(Settings.CrossCardPlaneCount, 2, 5);
		Settings.MultiBillboardClusterCount =
			FMath::Clamp(Settings.MultiBillboardClusterCount, 1, 128);
		Settings.MultiBillboardsPerCluster =
			FMath::Clamp(Settings.MultiBillboardsPerCluster, 2, 8);
		Settings.TrunkTrianglePercentage =
			FMath::Clamp(Settings.TrunkTrianglePercentage, 0.05f, 1.0f);
		Settings.TargetTexelsPerMeter =
			FMath::Max(Settings.TargetTexelsPerMeter, 0.01);
		Settings.MinimumTextureAtlasResolution =
			FMath::Clamp(
				Settings.MinimumTextureAtlasResolution,
				UE::FoliageBaker::TextureResolution::MinimumSupportedAtlasResolution,
				UE::FoliageBaker::TextureResolution::MaximumSupportedAtlasResolution);
		Settings.TextureAtlasResolution =
			FMath::Clamp(
				Settings.TextureAtlasResolution,
				UE::FoliageBaker::TextureResolution::MinimumSupportedAtlasResolution,
				UE::FoliageBaker::TextureResolution::MaximumSupportedAtlasResolution);
		Settings.AlphaCropGuardPixels = FMath::Clamp(Settings.AlphaCropGuardPixels, 2, 16);
		Settings.MipMaskCoverageThreshold =
			FMath::Clamp(Settings.MipMaskCoverageThreshold, 0.01f, 1.0f);
	}

	FFoliageBakerCardBakeResult BuildCardBakeResult(const FProxyAssetBuildResult& BuildResult)
	{
		FFoliageBakerCardBakeResult Result;
		Result.bSucceeded = BuildResult.bSucceeded;
		Result.ProxyMesh = BuildResult.ProxyMesh;
		Result.SourceMeshLODIndex = BuildResult.SourceMeshLODIndex;
		Result.ColorAlphaMaskTexture = BuildResult.AtlasTexture;
		Result.NormalMaskDepthTexture = BuildResult.NormalAtlasTexture;
		Result.MaterialInstance = BuildResult.Material;
		Result.Report = BuildResult.Report;
		AppendCardCreatedAssets(BuildResult, Result.CreatedAssets);
		return Result;
	}
}


bool FFoliageBakerCardBaker::BakesPRTShadowTex(
	const UFoliageBakerCardsSettings& Settings)
{
	// MultiBillboard has no PRTShadowTex output; its panel hides the option.
	return Settings.Mode != EFoliageBakerCardMode::MultiBillboard
		&& Settings.bBakePRTShadowTex;
}

FFoliageBakerProxyPreflightRequest FFoliageBakerCardBaker::BuildPreflightRequest(
	const UFoliageBakerCardsSettings& Settings)
{
	return FFoliageBakerProxyPreflight::MakeRequest(
		Settings,
		BuildSourceLODAssetParams(Settings),
		GetCardMeshAssetSuffix(Settings),
		BakesPRTShadowTex(Settings)
			? TOptional<FString>(Settings.PRTShadowTextureSuffix)
			: TOptional<FString>());
}

FFoliageBakerCardBakeResult FFoliageBakerCardBaker::Bake(
	UStaticMesh& SourceStaticMesh,
	UMaterialInstanceConstant& MaterialTemplate,
	const UFoliageBakerCardsSettings& Settings,
	const FFoliageBakerProxyPreflightResult& PreflightResult)
{
	// The bake works on its own copy of the settings, so it can normalize the
	// values that the panel and the config file do not guarantee.
	const TStrongObjectPtr<UFoliageBakerCardsSettings> BakeSettings(
		DuplicateObject<UFoliageBakerCardsSettings>(
			&Settings,
			GetTransientPackage()));
	BakeSettings->bBakePRTShadowTex = BakesPRTShadowTex(Settings);

	FString ValidationFailureReport;
	if (!ValidateCardBakeRequest(
			SourceStaticMesh,
			*BakeSettings,
			ValidationFailureReport))
	{
		FFoliageBakerCardBakeResult Result;
		Result.Report = MoveTemp(ValidationFailureReport);
		return Result;
	}
	ClampCardBakeSettings(*BakeSettings);

	FProxyAssetBuildResult InternalResult;
	{
		FCardBakePipeline Pipeline(
			SourceStaticMesh,
			MaterialTemplate,
			*BakeSettings,
			PreflightResult);
		InternalResult = Pipeline.Run();
	}
	return BuildCardBakeResult(InternalResult);
}
