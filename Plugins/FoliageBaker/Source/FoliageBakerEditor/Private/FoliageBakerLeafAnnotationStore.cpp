#include "FoliageBakerLeafAnnotationStore.h"

#include "Containers/StringConv.h"
#include "JsonObjectConverter.h"
#include "Materials/MaterialInterface.h"
#include "Misc/Change.h"
#include "Misc/ITransaction.h"
#include "Misc/SecureHash.h"
#include "ScopedTransaction.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "FFoliageBakerLeafAnnotationStore"

const FName FFoliageBakerLeafAnnotationStore::MetadataKey(
	TEXT("FoliageBaker.LeafAnnotations"));

namespace
{
	void WriteAnnotations(
		UMaterialInterface& LeafMaterial,
		const FFoliageBakerLeafMaterialAnnotations& Annotations)
	{
		FMetaData& MetaData = LeafMaterial.GetPackage()->GetMetaData();
		if (Annotations.AnnotationsByIslandKey.IsEmpty())
		{
			MetaData.RemoveValue(
				&LeafMaterial,
				FFoliageBakerLeafAnnotationStore::MetadataKey);
		}
		else
		{
			FString AnnotationsJson;
			const int64 CheckFlags = 0;
			const int64 SkipFlags = 0;
			const int32 Indent = 0;
			const bool bPrettyPrint = false;
			FJsonObjectConverter::UStructToJsonObjectString(
				Annotations,
				AnnotationsJson,
				CheckFlags,
				SkipFlags,
				Indent,
				nullptr,
				bPrettyPrint);
			MetaData.SetValue(
				&LeafMaterial,
				FFoliageBakerLeafAnnotationStore::MetadataKey,
				*AnnotationsJson);
		}
		LeafMaterial.MarkPackageDirty();
	}

	// The undo record of one edit of a leaf material's annotations. Undo
	// writes the annotations from before the edit, redo the ones after it.
	class FLeafAnnotationChange final : public FCommandChange
	{
	public:
		FLeafAnnotationChange(
			FFoliageBakerLeafMaterialAnnotations InBefore,
			FFoliageBakerLeafMaterialAnnotations InAfter)
			: Before(MoveTemp(InBefore))
			, After(MoveTemp(InAfter))
		{
		}

		// FChange hands over the edited object as a raw UObject pointer.
		virtual void Apply(UObject* Object) override
		{
			Write(Object, After);
		}

		virtual void Revert(UObject* Object) override
		{
			Write(Object, Before);
		}

		virtual FString ToString() const override
		{
			return TEXT("Edit Foliage Baker leaf annotations");
		}

	private:
		static void Write(
			UObject* Object,
			const FFoliageBakerLeafMaterialAnnotations& Annotations)
		{
			const TObjectPtr<UMaterialInterface> LeafMaterial =
				Cast<UMaterialInterface>(Object);
			if (LeafMaterial)
			{
				WriteAnnotations(*LeafMaterial, Annotations);
			}
		}

		FFoliageBakerLeafMaterialAnnotations Before;
		FFoliageBakerLeafMaterialAnnotations After;
	};
}

FString FFoliageBakerLeafAnnotationStore::MakeIslandKey(
	const FString& UVIslandSignature)
{
	const FTCHARToUTF8 SignatureUtf8(*UVIslandSignature);
	return FSHA1::HashBuffer(
		SignatureUtf8.Get(),
		SignatureUtf8.Length()).ToString();
}

FFoliageBakerLeafMaterialAnnotations FFoliageBakerLeafAnnotationStore::Load(
	const UMaterialInterface& LeafMaterial)
{
	FFoliageBakerLeafMaterialAnnotations Annotations;
	FMetaData& MetaData = LeafMaterial.GetPackage()->GetMetaData();
	if (MetaData.HasValue(&LeafMaterial, MetadataKey))
	{
		FJsonObjectConverter::JsonObjectStringToUStruct(
			MetaData.GetValue(&LeafMaterial, MetadataKey),
			&Annotations);
	}
	return Annotations;
}

void FFoliageBakerLeafAnnotationStore::Save(
	UMaterialInterface& LeafMaterial,
	const FFoliageBakerLeafMaterialAnnotations& Annotations)
{
	const FScopedTransaction Transaction(
		LOCTEXT("EditLeafAnnotations", "Edit Leaf Annotations"));
	if (GUndo)
	{
		GUndo->StoreUndo(
			&LeafMaterial,
			MakeUnique<FLeafAnnotationChange>(
				Load(LeafMaterial),
				Annotations));
	}
	WriteAnnotations(LeafMaterial, Annotations);
}

#undef LOCTEXT_NAMESPACE
