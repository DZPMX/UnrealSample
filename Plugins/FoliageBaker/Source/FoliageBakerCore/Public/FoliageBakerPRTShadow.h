#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerPlaneCover.h"
#include "UObject/StrongObjectPtr.h"

class FFoliageBakerAssetTransaction;
class FFoliageBakerBakeMaterialOverrideSet;
class UStaticMesh;
class UTexture2D;
struct FFoliageBakerDepthCorrectTileRequest;
struct FFoliageBakerTextureAssetParams;

namespace UE::FoliageBaker::PRTShadow
{
	inline constexpr TCHAR TextureParameterName[] = TEXT("PRTShadowTex");
	inline constexpr TCHAR EnableParameterName[] = TEXT("UsePRTShadowTex");
	inline constexpr int32 AtlasMaxDimension = 512;
	inline const FColor UnoccludedCoefficients(128, 128, 128, 255);

	// RGB stores directional coefficients in this basis. A stores the constant term.
	struct FCoefficientFrame
	{
		FVector AxisX = FVector::ForwardVector;
		FVector AxisY = FVector::RightVector;
		FVector AxisZ = FVector::UpVector;
	};

	class FOLIAGEBAKERCORE_API FBaker final
	{
	public:
		bool CaptureShadowMaps(
			const UStaticMesh& SourceMesh,
			const FBoxSphereBounds& SourceLODBounds,
			const FBoxSphereBounds& FixedFrameBounds,
			const TArray<PlaneCover::FSourceTriangle>& BakeTriangles,
			const TArray<PlaneCover::FSourceTriangle>& FixedFrameTriangles,
			const FFoliageBakerBakeMaterialOverrideSet& MaterialOverrides,
			FString& OutError);

		FColor FitTexel(
			const FVector& SourcePosition,
			const FCoefficientFrame& Frame) const;

	private:
		struct FShadowMap
		{
			PlaneCover::FPlaneProxyPlaneInfo Projection;
			FIntPoint Size = FIntPoint::ZeroValue;
			FVector4f SampleBasis = FVector4f(ForceInitToZero);
			/** Empty when the source casts no shadow from this direction. */
			TArray<FColor> TriangleIdAndDepth;
		};

		float SampleVisibility(const FVector& SourcePosition, const FShadowMap& Map) const;

		FBoxSphereBounds SourceBounds = FBoxSphereBounds(ForceInitToZero);
		TArray<FShadowMap> ShadowMaps;
		FMatrix InverseNormalMatrix = FMatrix(ForceInitToZero);
	};

	FOLIAGEBAKERCORE_API FVector ReconstructReceiverPosition(
		const FFoliageBakerDepthCorrectTileRequest& Capture,
		const PlaneCover::FPlaneProxyPlaneInfo& Plane,
		int32 X,
		int32 Y,
		uint8 EncodedDepth);

	FOLIAGEBAKERCORE_API FIntPoint GetCardAtlasSize(
		FIntPoint SourceSize,
		const TArray<PlaneCover::FPlaneProxyPlaneInfo>& Planes);

	FOLIAGEBAKERCORE_API TStrongObjectPtr<UTexture2D> CreateAtlasTextureAsset(
		const UStaticMesh& SourceMesh,
		FFoliageBakerAssetTransaction& Transaction,
		FFoliageBakerTextureAssetParams Params,
		const TArray<FColor>& SourcePixels,
		FIntPoint SourceSize,
		const TArray<PlaneCover::FPlaneProxyPlaneInfo>& Planes,
		FString& OutError);
}
