#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerProxyBakeSettings.h"

#include "FoliageBakerBillboardCloudsSettings.generated.h"

UENUM()
enum class EBillboardCloudsCrackReductionMode : uint8
{
	Off UMETA(DisplayName = "Off"),
	ScaledEnvelopeClip UMETA(DisplayName = "Scaled Envelope-Clipped Projection")
};

UENUM()
enum class EBillboardCloudsDoubleSidedBakeMode : uint8
{
	Off UMETA(DisplayName = "Off"),
	TrunkCardsOnly UMETA(DisplayName = "Trunk Cards Only"),
	BillboardPlanesOnly UMETA(DisplayName = "Billboard Planes Only"),
	AllPlanes UMETA(DisplayName = "All Planes")
};

UENUM()
enum class EBillboardCloudsTrunkCardAtlasScale : uint8
{
	HalfX UMETA(DisplayName = "0.5x"),
	OneX UMETA(DisplayName = "1.0x"),
	OnePointFiveX UMETA(DisplayName = "1.5x"),
	TwoX UMETA(DisplayName = "2.0x")
};

UCLASS(config = EditorPerProjectUserSettings, Transient, PrioritizeCategories = ("Mesh", "Feature", "Asset", "Material"), meta = (DisplayName = "Foliage Baker - Billboard Clouds"))
class FOLIAGEBAKERBILLBOARDCLOUDS_API UFoliageBakerBillboardCloudsSettings : public UFoliageBakerProxyBakeSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(config, EditAnywhere, Category = "Feature|Plane Cover", meta = (ClampMin = "0.0", ToolTip = "Relative object-space tolerance used by K-Means proxy footprint padding and minimum extent. The analyzer multiplies this by the selected mesh bounds sphere radius."))
	double RelativeError = 0.02;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Plane Cover", meta = (ClampMin = "0.0", ToolTip = "Minimum K-Means proxy footprint tolerance in Unreal centimeters."))
	double MinimumErrorCm = 1.0;

	UPROPERTY(config, EditAnywhere, Category = "Feature|K-Means", meta = (ClampMin = "1", ClampMax = "512", ToolTip = "Target number of billboard planes for budget-driven K-Means clustering."))
	int32 KMeansPlaneCount = 64;

	UPROPERTY(config, EditAnywhere, Category = "Feature|K-Means", meta = (ClampMin = "1", ClampMax = "512", ToolTip = "Maximum assignment/refit iterations for the K-Means solver."))
	int32 KMeansMaxIterations = 512;

	UPROPERTY(config, EditAnywhere, Category = "Feature|K-Means", meta = (ToolTip = "Crack reduction for K-Means. Scaled Envelope-Clipped Projection clips cross-plane projection fragments against a scaled neighbor envelope before GPU material baking."))
	EBillboardCloudsCrackReductionMode KMeansCrackReductionMode = EBillboardCloudsCrackReductionMode::ScaledEnvelopeClip;

	UPROPERTY(config, EditAnywhere, Category = "Feature|K-Means", meta = (ClampMin = "0.0", ClampMax = "1.0", EditCondition = "KMeansCrackReductionMode == EBillboardCloudsCrackReductionMode::ScaledEnvelopeClip", EditConditionHides, ToolTip = "Scale applied to the K-Means crack-reduction envelope before clipping cross-plane projection fragments. 1.0 keeps the full envelope; smaller values reduce overfill on alpha-card foliage."))
	double KMeansCrackReductionProjectionScale = 0.75;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Trunk Cards", meta = (ToolTip = "Route matching trunk/branch material triangles into a fixed vertical cross-card pass instead of K-Means clustering."))
	bool bEnableTrunkCards = true;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Trunk Cards", meta = (ClampMin = "2", ClampMax = "8", EditCondition = "bEnableTrunkCards", EditConditionHides, ToolTip = "Number of evenly spaced vertical trunk cross-card planes, from 2 to 8."))
	int32 TrunkCardPlaneCount = 4;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Trunk Cards", meta = (EditCondition = "bEnableTrunkCards", EditConditionHides, ToolTip = "Resolution weight for trunk cross-card atlas tiles during packing. Values below 1 reduce trunk tile resolution; values above 1 increase it while reducing space available to foliage billboard tiles."))
	EBillboardCloudsTrunkCardAtlasScale TrunkCardAtlasScale = EBillboardCloudsTrunkCardAtlasScale::OneX;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Trunk Cards", meta = (ToolTip = "Materials whose instance or parent name contains a keyword are classified as trunk (0.5); the rest are leaf (1). With Trunk Cards enabled, the matches also go to the trunk cross-card planes."))
	TArray<FString> TrunkCardMaterialKeywords = { TEXT("Trunk") };

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture", meta = (DisplayName = "Enable Alpha Crop", ToolTip = "Crop each billboard tile to the outer bounds of its painted alpha before final packing. Removes transparent borders; interior alpha holes are kept."))
	bool bEnableAlphaAwareTileCrop = true;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture", meta = (ClampMin = "2", ClampMax = "16", DisplayName = "Alpha Crop Guard", EditCondition = "bEnableAlphaAwareTileCrop", EditConditionHides, ToolTip = "Extra prepass pixels retained around the detected alpha-painted bounds. Their world-space size follows the active Auto target-density or Manual packed-atlas prepass."))
	int32 AlphaAwareTileCropGuardPixels = 2;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture|Mip", meta = (DisplayName = "Preserve Alpha Mask Values", ToolTip = "Build the coverage-mask mips separately inside every atlas tile, so BaseColor alpha stays exactly 0 or 1. Normal B and A use their own mip filtering."))
	bool bPreserveAlphaMaskValues = true;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture|Mip", meta = (ClampMin = "0.01", ClampMax = "1.0", EditCondition = "bPreserveAlphaMaskValues", EditConditionHides, DisplayName = "Mip Mask Coverage Threshold", ToolTip = "Minimum fraction of covered Mip 0 samples required to keep a destination mip pixel. Lower values preserve fuller foliage silhouettes; higher values remove more thin coverage."))
	float MipMaskCoverageThreshold = 0.35f;

	UPROPERTY(config, EditAnywhere, Category = "Feature|Texture", meta = (ToolTip = "Bake a separate back-side atlas tile for selected proxy planes. The material uses TwoSidedSign to sample UV0 on front faces and UV1 on back faces."))
	EBillboardCloudsDoubleSidedBakeMode DoubleSidedBakeMode = EBillboardCloudsDoubleSidedBakeMode::AllPlanes;

};
