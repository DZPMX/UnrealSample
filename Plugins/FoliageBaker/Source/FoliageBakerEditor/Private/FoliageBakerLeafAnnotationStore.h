#pragma once

#include "CoreMinimal.h"

#include "FoliageBakerLeafAnnotationStore.generated.h"

class UMaterialInterface;

/**
 * The PivotUV and TipUV marked on one UV0 island of a leaf material. Either
 * point can still be missing while the island is being annotated.
 */
USTRUCT()
struct FFoliageBakerLeafUVAnnotation
{
	GENERATED_BODY()

	UPROPERTY()
	bool bHasPivot = false;

	UPROPERTY()
	bool bHasTip = false;

	UPROPERTY()
	FVector2f PivotUV = FVector2f::ZeroVector;

	UPROPERTY()
	FVector2f TipUV = FVector2f::ZeroVector;

	bool operator==(const FFoliageBakerLeafUVAnnotation& Other) const = default;
};

/** Every leaf annotation of one leaf material, as the material asset stores it. */
USTRUCT()
struct FFoliageBakerLeafMaterialAnnotations
{
	GENERATED_BODY()

	/** Keyed by FFoliageBakerLeafAnnotationStore::MakeIslandKey. */
	UPROPERTY()
	TMap<FString, FFoliageBakerLeafUVAnnotation> AnnotationsByIslandKey;

	bool operator==(const FFoliageBakerLeafMaterialAnnotations& Other) const
	{
		return AnnotationsByIslandKey.OrderIndependentCompareEqual(
			Other.AnnotationsByIslandKey);
	}
};

/**
 * Keeps leaf annotations in the leaf material asset, so every Static Mesh that
 * uses the material and has the same UV0 islands shares them.
 *
 * The annotations are JSON text in the material package's metadata under
 * MetadataKey. Package metadata is editor data: it is saved with the material
 * asset and is not cooked.
 */
class FFoliageBakerLeafAnnotationStore final
{
public:
	/** The package metadata key on the leaf material that holds its annotations. */
	static const FName MetadataKey;

	/**
	 * Identifies a UV0 island inside a leaf material's annotations: the SHA-1
	 * of the island's UV0 signature as UTF-8 text. The signature lists every
	 * triangle of the island, which is too long to store once per island.
	 */
	static FString MakeIslandKey(const FString& UVIslandSignature);

	/** Reads the annotations stored in the material. Empty when it has none. */
	static FFoliageBakerLeafMaterialAnnotations Load(
		const UMaterialInterface& LeafMaterial);

	/**
	 * Writes the annotations into the material as one undoable edit and marks
	 * its package unsaved. Removes the stored value when no island is
	 * annotated.
	 */
	static void Save(
		UMaterialInterface& LeafMaterial,
		const FFoliageBakerLeafMaterialAnnotations& Annotations);
};
