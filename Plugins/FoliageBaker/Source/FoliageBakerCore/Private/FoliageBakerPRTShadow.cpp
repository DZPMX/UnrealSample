#include "FoliageBakerPRTShadow.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "FoliageBakerAssetBuilder.h"
#include "FoliageBakerMaskedMaterialBaker.h"
#include "FoliageBakerProjectedMaterialBake.h"
#include "ImageCore.h"
#include "Materials/Material.h"

namespace UE::FoliageBaker::PRTShadow
{
	namespace
	{
		constexpr int32 HemisphereSampleCount = 12;
		constexpr double GoldenAngle = 2.39996322972865332;
		constexpr int32 ShadowMapMaxDimension = 1024;
		constexpr int32 ShadowMapMinDimension = 16;
		constexpr int32 PcfRadius = 2;
		constexpr double DepthBias = 2.0 / 255.0;
		constexpr int32 BlockSize = 4;
		constexpr PlaneCover::EAtlasVConvention ShadowMapVConvention =
			PlaneCover::EAtlasVConvention::GeometryMinVToTextureMaxV;

		double DepthRadius(const FBoxSphereBounds& Bounds)
		{
			return FMath::Max(static_cast<double>(Bounds.SphereRadius), UE_DOUBLE_SMALL_NUMBER);
		}

		uint8 EncodeCoefficient(double UnitValue)
		{
			return static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(UnitValue, 0.0, 1.0) * 255.0));
		}

		FIntPoint BuildShadowProjection(
			const TArray<PlaneCover::FSourceTriangle>& Triangles,
			const FBoxSphereBounds& Bounds,
			const FVector& DirectionToLight,
			PlaneCover::FPlaneProxyPlaneInfo& OutPlane)
		{
			OutPlane.Normal = DirectionToLight.GetSafeNormal();
			OutPlane.Rho = FVector::DotProduct(Bounds.Origin, OutPlane.Normal);
			OutPlane.AxisU = FVector::CrossProduct(FVector::UpVector, OutPlane.Normal).GetSafeNormal();
			OutPlane.AxisV = FVector::CrossProduct(OutPlane.Normal, OutPlane.AxisU).GetSafeNormal();
			OutPlane.MinU = TNumericLimits<double>::Max();
			OutPlane.MaxU = TNumericLimits<double>::Lowest();
			OutPlane.MinV = TNumericLimits<double>::Max();
			OutPlane.MaxV = TNumericLimits<double>::Lowest();
			for (const PlaneCover::FSourceTriangle& Triangle : Triangles)
			{
				for (const FVector& Position : Triangle.Vertices)
				{
					const double U = FVector::DotProduct(Position, OutPlane.AxisU);
					const double V = FVector::DotProduct(Position, OutPlane.AxisV);
					OutPlane.MinU = FMath::Min(OutPlane.MinU, U);
					OutPlane.MaxU = FMath::Max(OutPlane.MaxU, U);
					OutPlane.MinV = FMath::Min(OutPlane.MinV, V);
					OutPlane.MaxV = FMath::Max(OutPlane.MaxV, V);
				}
			}

			const double Width = OutPlane.MaxU - OutPlane.MinU;
			const double Height = OutPlane.MaxV - OutPlane.MinV;
			const double Extent = FMath::Max(FMath::Max(Width, Height), UE_DOUBLE_SMALL_NUMBER);
			auto GetDimension = [Extent](const double AxisExtent)
			{
				return FMath::Clamp(
					Align(FMath::RoundToInt(ShadowMapMaxDimension * AxisExtent / Extent), BlockSize),
					ShadowMapMinDimension,
					ShadowMapMaxDimension);
			};
			const FIntPoint Size(GetDimension(Width), GetDimension(Height));
			const double MarginU = Width * PcfRadius / (Size.X - 2 * PcfRadius);
			const double MarginV = Height * PcfRadius / (Size.Y - 2 * PcfRadius);
			OutPlane.MinU -= MarginU;
			OutPlane.MaxU += MarginU;
			OutPlane.MinV -= MarginV;
			OutPlane.MaxV += MarginV;
			return Size;
		}

		bool CaptureShadowDepth(
			const UStaticMesh& SourceMesh,
			const FBoxSphereBounds& SourceLODBounds,
			const FBoxSphereBounds& FixedFrameBounds,
			const TArray<PlaneCover::FSourceTriangle>& BakeTriangles,
			const TArray<int32>& TriangleIndices,
			const TArray<int32>& MaterialIndices,
			const FFoliageBakerBakeMaterialOverrideSet& MaterialOverrides,
			const PlaneCover::FPlaneProxyPlaneInfo& Projection,
			FIntPoint Size,
			TArray<FColor>& OutDepth,
			FString& OutError)
		{
			FFoliageBakerDepthCorrectTileRequest Request;
			Request.TextureSize = Size;
			Request.CaptureRayDirection = -Projection.Normal;
			Request.ProjectionAxisU = Projection.AxisU;
			Request.ProjectionAxisV = Projection.AxisV;
			Request.ProjectionMinU = Projection.MinU;
			Request.ProjectionMaxU = Projection.MaxU;
			Request.ProjectionMinV = Projection.MinV;
			Request.ProjectionMaxV = Projection.MaxV;
			Request.SourceBounds = FixedFrameBounds;
			Request.bFlipProjectionV = true;
			Request.bBakeBaseColor = false;
			Request.bBakeObjectSpaceNormal = false;
			Request.Materials.Reserve(MaterialIndices.Num());

			const TArray<FStaticMaterial>& Materials = SourceMesh.GetStaticMaterials();
			const TArray<PlaneCover::FCrackReductionProjection> NoCrackReduction;
			for (const int32 MaterialIndex : MaterialIndices)
			{
				FFoliageBakerDepthCorrectTileMaterialInput& Input = Request.Materials.AddDefaulted_GetRef();
				Input.MaterialInterface = MaterialOverrides.ResolveMaterial(MaterialIndex);
				if (!Input.MaterialInterface && Materials.IsValidIndex(MaterialIndex))
				{
					Input.MaterialInterface.Reset(Materials[MaterialIndex].MaterialInterface.Get());
				}
				if (!Input.MaterialInterface)
				{
					Input.MaterialInterface.Reset(UMaterial::GetDefaultMaterial(MD_Surface));
				}

				Input.MeshDescription = MakeUnique<FMeshDescription>();
				ProjectedMaterialBake::FPlaneSideBakeParams GeometryParams;
				GeometryParams.CaptureRayDirection = Request.CaptureRayDirection;
				GeometryParams.AtlasVConvention = ShadowMapVConvention;
				GeometryParams.MaterialIndexFilter = MaterialIndex;
				int32 MatchingTriangleCount = 0;
				if (!ProjectedMaterialBake::BuildPlaneSideBakeInputs(
						BakeTriangles,
						TriangleIndices,
						NoCrackReduction,
						Projection,
						GeometryParams,
						*Input.MeshDescription,
						Input.MeshSettings.CustomTextureCoordinates,
						MatchingTriangleCount,
						OutError,
						Input.RasterSourceTriangleIndices))
				{
					return false;
				}

				Input.MeshSettings.MeshDescription = Input.MeshDescription.Get();
				Input.MeshSettings.Mesh = &SourceMesh;
				Input.MeshSettings.MaterialIndices.Add(0);
				Input.MeshSettings.TextureCoordinateBox = FBox2D(FVector2D::ZeroVector, FVector2D::UnitVector);
				Input.MeshSettings.TextureCoordinateIndex = 0;
				Input.MeshSettings.LightMapIndex = 0;
				Input.MeshSettings.PrimitiveData = FPrimitiveData(SourceLODBounds);
			}

			FFoliageBakerDepthCorrectTileResult Result;
			if (!FFoliageBakerMaskedMaterialBaker::BakeDepthCorrectTile(Request, Result, OutError))
			{
				return false;
			}
			OutDepth = MoveTemp(Result.SourceTriangleIdAndDepth);
			return true;
		}

		TMap<int32, int32> ScaleTileEdges(const TSet<int32>& TileEdges, int32 SourceLength, int32 TargetLength)
		{
			TArray<int32> SortedEdges = TileEdges.Array();
			SortedEdges.Sort();
			TMap<int32, int32> Result;
			Result.Reserve(SortedEdges.Num());
			int32 PreviousTargetEdge = -1;
			for (int32 Index = 0; Index < SortedEdges.Num(); ++Index)
			{
				const int32 SourceEdge = SortedEdges[Index];
				const int32 RoundedEdge = FMath::RoundToInt(static_cast<double>(SourceEdge) * TargetLength / SourceLength);
				const int32 RemainingEdges = SortedEdges.Num() - 1 - Index;
				// Keep shared edges shared and reserve a texel between distinct edges.
				const int32 TargetEdge = FMath::Clamp(
					RoundedEdge, PreviousTargetEdge + 1, TargetLength - RemainingEdges);
				Result.Add(SourceEdge, TargetEdge);
				PreviousTargetEdge = TargetEdge;
			}
			return Result;
		}

		void ResizeTile(
			const TArray<FColor>& SourcePixels,
			FIntPoint SourceSize,
			const FIntRect& SourceRect,
			TArray<FColor>& TargetPixels,
			FIntPoint TargetSize,
			const FIntRect& TargetRect)
		{
			FImage SourceTile(SourceRect.Width(), SourceRect.Height(), 1, ERawImageFormat::BGRA8, EGammaSpace::Linear);
			for (int32 Row = 0; Row < SourceRect.Height(); ++Row)
			{
				FMemory::Memcpy(
					SourceTile.RawData.GetData() + Row * SourceRect.Width() * sizeof(FColor),
					SourcePixels.GetData() + (SourceRect.Min.Y + Row) * SourceSize.X + SourceRect.Min.X,
					SourceRect.Width() * sizeof(FColor));
			}
			FImage TargetTile(TargetRect.Width(), TargetRect.Height(), 1, ERawImageFormat::BGRA8, EGammaSpace::Linear);
			const FImageCore::EResizeImageFilter Filter =
				TargetRect.Width() < SourceRect.Width() || TargetRect.Height() < SourceRect.Height()
					? FImageCore::EResizeImageFilter::Box
					: FImageCore::EResizeImageFilter::Bilinear;
			FImageCore::ResizeImage(SourceTile, TargetTile, Filter);
			for (int32 Row = 0; Row < TargetRect.Height(); ++Row)
			{
				FMemory::Memcpy(
					TargetPixels.GetData() + (TargetRect.Min.Y + Row) * TargetSize.X + TargetRect.Min.X,
					TargetTile.RawData.GetData() + Row * TargetRect.Width() * sizeof(FColor),
					TargetRect.Width() * sizeof(FColor));
			}
		}
	}

	bool FBaker::CaptureShadowMaps(
		const UStaticMesh& SourceMesh,
		const FBoxSphereBounds& SourceLODBounds,
		const FBoxSphereBounds& FixedFrameBounds,
		const TArray<PlaneCover::FSourceTriangle>& BakeTriangles,
		const TArray<PlaneCover::FSourceTriangle>& FixedFrameTriangles,
		const FFoliageBakerBakeMaterialOverrideSet& MaterialOverrides,
		FString& OutError)
	{
		SourceBounds = FixedFrameBounds;
		ShadowMaps.Reset(HemisphereSampleCount);
		TArray<int32> TriangleIndices;
		TriangleIndices.Reserve(BakeTriangles.Num());
		TSet<int32> MaterialSet;
		for (int32 Index = 0; Index < BakeTriangles.Num(); ++Index)
		{
			TriangleIndices.Add(Index);
			MaterialSet.Add(BakeTriangles[Index].MaterialIndex);
		}
		TArray<int32> MaterialIndices = MaterialSet.Array();
		MaterialIndices.Sort();

		FMatrix NormalMatrix(ForceInitToZero);
		for (int32 SampleIndex = 0; SampleIndex < HemisphereSampleCount; ++SampleIndex)
		{
			const double Z = (SampleIndex + 0.5) / HemisphereSampleCount;
			const double Radial = FMath::Sqrt(1.0 - Z * Z);
			const double Azimuth = GoldenAngle * SampleIndex;
			const FVector Direction(Radial * FMath::Cos(Azimuth), Radial * FMath::Sin(Azimuth), Z);
			const double Basis[] = {1.0, Direction.X, Direction.Y, Direction.Z};
			for (int32 Row = 0; Row < UE_ARRAY_COUNT(Basis); ++Row)
			{
				for (int32 Column = 0; Column < UE_ARRAY_COUNT(Basis); ++Column)
				{
					NormalMatrix.M[Row][Column] += Basis[Row] * Basis[Column];
				}
			}

			FShadowMap& Map = ShadowMaps.AddDefaulted_GetRef();
			Map.SampleBasis = FVector4f(
				1.0f, static_cast<float>(Direction.X), static_cast<float>(Direction.Y), static_cast<float>(Direction.Z));
			Map.Size = BuildShadowProjection(FixedFrameTriangles, SourceBounds, Direction, Map.Projection);
			if (!CaptureShadowDepth(
					SourceMesh, SourceLODBounds, SourceBounds, BakeTriangles, TriangleIndices,
					MaterialIndices, MaterialOverrides, Map.Projection, Map.Size,
					Map.TriangleIdAndDepth, OutError))
			{
				OutError = FString::Printf(TEXT("PRTShadowTex direction %d: %s"), SampleIndex + 1, *OutError);
				return false;
			}
		}

		// The fixed hemisphere sample basis has rank four. TransformFVector4 uses row vectors.
		InverseNormalMatrix = NormalMatrix.Inverse().GetTransposed();
		return true;
	}

	float FBaker::SampleVisibility(const FVector& SourcePosition, const FShadowMap& Map) const
	{
		const PlaneCover::FPlaneProxyPlaneInfo& Plane = Map.Projection;
		const double U = (FVector::DotProduct(SourcePosition, Plane.AxisU) - Plane.MinU)
			/ (Plane.MaxU - Plane.MinU);
		const double V = 1.0 - (FVector::DotProduct(SourcePosition, Plane.AxisV) - Plane.MinV)
			/ (Plane.MaxV - Plane.MinV);
		if (U < 0.0 || U > 1.0 || V < 0.0 || V > 1.0)
		{
			return 1.0f;
		}

		const int32 CenterX = FMath::RoundToInt(U * Map.Size.X - 0.5);
		const int32 CenterY = FMath::RoundToInt(V * Map.Size.Y - 0.5);
		const int32 MinX = FMath::Max(0, CenterX - PcfRadius);
		const int32 MinY = FMath::Max(0, CenterY - PcfRadius);
		const int32 MaxX = FMath::Min(Map.Size.X - 1, CenterX + PcfRadius);
		const int32 MaxY = FMath::Min(Map.Size.Y - 1, CenterY + PcfRadius);
		// Linear reversed depth grows toward the light. An uncovered tap passes.
		const double ReceiverDepth = FMath::Clamp(0.5 + FVector::DotProduct(
			SourcePosition - SourceBounds.Origin, Plane.Normal) / (2.0 * DepthRadius(SourceBounds)), 0.0, 1.0);
		int32 UnoccludedTaps = 0;
		for (int32 Y = MinY; Y <= MaxY; ++Y)
		{
			for (int32 X = MinX; X <= MaxX; ++X)
			{
				const FColor& Depth = Map.TriangleIdAndDepth[Y * Map.Size.X + X];
				if (FFoliageBakerMaskedMaterialBaker::DecodeSourceTriangleId(Depth) == INDEX_NONE
					|| ReceiverDepth >= Depth.A / 255.0 - DepthBias)
				{
					++UnoccludedTaps;
				}
			}
		}
		return static_cast<float>(static_cast<double>(UnoccludedTaps)
			/ ((MaxX - MinX + 1) * (MaxY - MinY + 1)));
	}

	FColor FBaker::FitTexel(const FVector& SourcePosition, const FCoefficientFrame& Frame) const
	{
		FVector4f RightHandSide(ForceInitToZero);
		for (const FShadowMap& Map : ShadowMaps)
		{
			RightHandSide += Map.SampleBasis * SampleVisibility(SourcePosition, Map);
		}
		const FVector4 Coefficients = InverseNormalMatrix.TransformFVector4(FVector4(RightHandSide));
		const FVector Directional(Coefficients.Y, Coefficients.Z, Coefficients.W);
		return FColor(
			EncodeCoefficient(0.5 + 0.5 * FVector::DotProduct(Directional, Frame.AxisX)),
			EncodeCoefficient(0.5 + 0.5 * FVector::DotProduct(Directional, Frame.AxisY)),
			EncodeCoefficient(0.5 + 0.5 * FVector::DotProduct(Directional, Frame.AxisZ)),
			EncodeCoefficient(Coefficients.X));
	}

	FVector ReconstructReceiverPosition(
		const FFoliageBakerDepthCorrectTileRequest& Capture,
		const PlaneCover::FPlaneProxyPlaneInfo& Plane,
		int32 X,
		int32 Y,
		uint8 EncodedDepth)
	{
		const double U = (X + 0.5) / Capture.TextureSize.X;
		const double TextureV = (Y + 0.5) / Capture.TextureSize.Y;
		const double V = Capture.bFlipProjectionV ? 1.0 - TextureV : TextureV;
		const FVector Ray = Capture.CaptureRayDirection.GetSafeNormal();
		const FVector PlanePoint = Plane.Normal * Plane.Rho
			+ Capture.ProjectionAxisU.GetSafeNormal() * FMath::Lerp(Capture.ProjectionMinU, Capture.ProjectionMaxU, U)
			+ Capture.ProjectionAxisV.GetSafeNormal() * FMath::Lerp(Capture.ProjectionMinV, Capture.ProjectionMaxV, V);
		const double SignedDepth = (1.0 - 2.0 * EncodedDepth / 255.0) * DepthRadius(Capture.SourceBounds);
		return PlanePoint + Ray * (SignedDepth - FVector::DotProduct(PlanePoint - Capture.SourceBounds.Origin, Ray));
	}

	FIntPoint GetCardAtlasSize(
		FIntPoint SourceSize,
		const TArray<PlaneCover::FPlaneProxyPlaneInfo>& Planes)
	{
		int32 TileCount = Planes.Num();
		for (const PlaneCover::FPlaneProxyPlaneInfo& Plane : Planes)
		{
			TileCount += Plane.bHasBackFaceAtlas ? 1 : 0;
		}
		// Two bounds per tile plus both atlas borders give at most 2 * TileCount + 1 intervals.
		const int32 MinimumDimension = Align(2 * TileCount + 1, BlockSize);
		const double Scale = static_cast<double>(AtlasMaxDimension) / FMath::Max(SourceSize.X, SourceSize.Y);
		return FIntPoint(
			FMath::Max(Align(FMath::RoundToInt(SourceSize.X * Scale), BlockSize), MinimumDimension),
			FMath::Max(Align(FMath::RoundToInt(SourceSize.Y * Scale), BlockSize), MinimumDimension));
	}

	TStrongObjectPtr<UTexture2D> CreateAtlasTextureAsset(
		const UStaticMesh& SourceMesh,
		FFoliageBakerAssetTransaction& Transaction,
		FFoliageBakerTextureAssetParams Params,
		const TArray<FColor>& SourcePixels,
		FIntPoint SourceSize,
		const TArray<PlaneCover::FPlaneProxyPlaneInfo>& Planes,
		FString& OutError)
	{
		const FIntPoint TargetSize(Params.Width, Params.Height);
		TArray<FColor> Pixels;
		Pixels.Init(UnoccludedCoefficients, TargetSize.X * TargetSize.Y);
		TArray<FIntRect> TileRects;
		TSet<int32> XEdges{0, SourceSize.X};
		TSet<int32> YEdges{0, SourceSize.Y};
		auto AddTile = [&TileRects, &XEdges, &YEdges](FIntPoint Min, FIntPoint Size)
		{
			const FIntPoint Max = Min + Size;
			TileRects.Emplace(Min, Max);
			XEdges.Add(Min.X);
			XEdges.Add(Max.X);
			YEdges.Add(Min.Y);
			YEdges.Add(Max.Y);
		};
		for (const PlaneCover::FPlaneProxyPlaneInfo& Plane : Planes)
		{
			AddTile(Plane.AtlasPixelMin, Plane.AtlasTileSize);
			if (Plane.bHasBackFaceAtlas)
			{
				AddTile(Plane.BackAtlasPixelMin, Plane.BackAtlasTileSize);
			}
		}
		const TMap<int32, int32> ScaledX = ScaleTileEdges(XEdges, SourceSize.X, TargetSize.X);
		const TMap<int32, int32> ScaledY = ScaleTileEdges(YEdges, SourceSize.Y, TargetSize.Y);
		for (const FIntRect& SourceRect : TileRects)
		{
			const FIntRect TargetRect(
				FIntPoint(ScaledX.FindRef(SourceRect.Min.X), ScaledY.FindRef(SourceRect.Min.Y)),
				FIntPoint(ScaledX.FindRef(SourceRect.Max.X), ScaledY.FindRef(SourceRect.Max.Y)));
			ResizeTile(SourcePixels, SourceSize, SourceRect, Pixels, TargetSize, TargetRect);
			Params.MipTileRects.Add(TargetRect);
		}
		Params.CompressionSettings = TC_BC7;
		Params.LODGroup = TEXTUREGROUP_WorldSpecular;
		Params.bSRGB = false;
		Params.bFillMipPaddingAlpha = true;
		Params.MipBackgroundColor = UnoccludedCoefficients;
		Params.EmptyPixelsError = TEXT("No PRTShadowTex atlas pixels were generated.");
		return FFoliageBakerAssetBuilder::CreateTextureAsset(SourceMesh, Transaction, Params, Pixels, OutError);
	}
}
