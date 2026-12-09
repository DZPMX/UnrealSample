#include "FoliageBakerMeshOutputDialog.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StaticMesh.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "StaticMeshResources.h"
#include "Styling/CoreStyle.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FoliageBakerMeshOutputDialog"

namespace
{
	// Shown by both dialogs while more queued meshes follow the one being asked
	// about. Checked means the answer is reused for those meshes.
	TSharedRef<SCheckBox> MakeApplyToRemainingMeshesCheckBox(
		const int32 RemainingMeshCount)
	{
		return SNew(SCheckBox)
			.IsChecked(ECheckBoxState::Checked)
			.Visibility(RemainingMeshCount > 0
				? EVisibility::Visible
				: EVisibility::Collapsed)
			[
				SNew(STextBlock)
					.Text(FText::Format(
						LOCTEXT(
							"ApplyToRemainingMeshes",
							"Apply to the {0} remaining queued {0}|plural(one=mesh,other=meshes)"),
						RemainingMeshCount))
			];
	}

	bool DoesGeneratedAssetExist(const FString& ObjectPath)
	{
		if (ObjectPath.IsEmpty())
		{
			return false;
		}

		if (FindObject<UObject>(nullptr, *ObjectPath))
		{
			return true;
		}

		const FAssetRegistryModule& AssetRegistryModule =
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>(
				TEXT("AssetRegistry"));
		if (AssetRegistryModule.Get().GetAssetByObjectPath(
				FSoftObjectPath(ObjectPath)).IsValid())
		{
			return true;
		}

		const FString PackageName =
			FPackageName::ObjectPathToPackageName(ObjectPath);
		return !PackageName.IsEmpty()
			&& FPackageName::DoesPackageExist(PackageName);
	}

	class SFoliageBakerExistingAssetDialog final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFoliageBakerExistingAssetDialog)
		{
		}
			SLATE_ARGUMENT(
				TArray<FFoliageBakerGeneratedAssetPath>,
				ConflictingAssets)
			SLATE_ARGUMENT(int32, RemainingMeshCount)
			SLATE_ARGUMENT(TSharedPtr<SWindow>, ParentWindow)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			ConflictingAssets = InArgs._ConflictingAssets;
			RemainingMeshCount = InArgs._RemainingMeshCount;
			ParentWindow = InArgs._ParentWindow;
			ApplyToRemainingMeshesCheckBox =
				MakeApplyToRemainingMeshesCheckBox(RemainingMeshCount);

			TSharedRef<SVerticalBox> AssetList = SNew(SVerticalBox);
			for (const FFoliageBakerGeneratedAssetPath& Asset :
				ConflictingAssets)
			{
				const FString ObjectPath = Asset.BuildObjectPath();
				AssetList->AddSlot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
							.Text(FText::FromString(
								Asset.DisplayName.IsEmpty()
									? ObjectPath
									: Asset.DisplayName))
							.Font(FCoreStyle::GetDefaultFontStyle(
								TEXT("Bold"),
								10))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
							.Text(FText::FromString(ObjectPath))
							.AutoWrapText(true)
					]
				];
			}

			ChildSlot
			[
				SNew(SBorder)
					.Padding(20.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(STextBlock)
								.Text(LOCTEXT("ExistingAssetsHeading", "Generated assets already exist"))
								.Font(FCoreStyle::GetDefaultFontStyle(
									TEXT("Bold"),
									14))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 6.0f, 0.0f, 14.0f)
						[
							SNew(STextBlock)
								.Text(LOCTEXT("ExistingAssetsPrompt", "Choose whether to update the existing assets in place or create a new uniquely named set."))
								.AutoWrapText(true)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SBox)
								.MinDesiredWidth(560.0f)
								.MaxDesiredHeight(260.0f)
								[
									SNew(SScrollBox)
									+ SScrollBox::Slot()
									[
										AssetList
									]
								]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 10.0f, 0.0f, 0.0f)
						[
							ApplyToRemainingMeshesCheckBox.ToSharedRef()
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 10.0f)
						[
							SNew(SSeparator)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Right)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SNew(SButton)
									.ContentPadding(FMargin(14.0f, 5.0f))
									.Text(LOCTEXT("UpdateExistingButton", "Update Existing"))
									.ToolTipText(LOCTEXT("UpdateExistingTooltip", "Update the listed assets in place. Other objects that reference them will see the new content."))
									.OnClicked(
										this,
										&SFoliageBakerExistingAssetDialog::
											UpdateExisting)
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(8.0f, 0.0f, 0.0f, 0.0f)
							[
								SNew(SButton)
									.ContentPadding(FMargin(14.0f, 5.0f))
									.Text(LOCTEXT("CreateNewButton", "Create New"))
									.ToolTipText(LOCTEXT("CreateNewTooltip", "Keep the existing assets unchanged and create uniquely named assets for this bake."))
									.OnClicked(
										this,
										&SFoliageBakerExistingAssetDialog::
											CreateNew)
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(8.0f, 0.0f, 0.0f, 0.0f)
							[
								SNew(SButton)
									.ContentPadding(FMargin(14.0f, 5.0f))
									.Text(LOCTEXT("CancelButton", "Cancel"))
									.OnClicked(
										this,
										&SFoliageBakerExistingAssetDialog::
											Cancel)
							]
						]
					]
			];
		}

		TOptional<EFoliageBakerExistingAssetPolicy> GetPolicy() const
		{
			return Policy;
		}

		bool ShouldApplyToRemainingMeshes() const
		{
			return bApplyToRemainingMeshes;
		}

	private:
		FReply UpdateExisting()
		{
			return CloseWithPolicy(
				EFoliageBakerExistingAssetPolicy::ReuseOrCreate);
		}

		FReply CreateNew()
		{
			return CloseWithPolicy(
				EFoliageBakerExistingAssetPolicy::CreateUnique);
		}

		FReply Cancel()
		{
			if (ParentWindow.IsValid())
			{
				ParentWindow.Pin()->RequestDestroyWindow();
			}
			return FReply::Handled();
		}

		FReply CloseWithPolicy(
			const EFoliageBakerExistingAssetPolicy InPolicy)
		{
			Policy = InPolicy;
			bApplyToRemainingMeshes = RemainingMeshCount > 0
				&& ApplyToRemainingMeshesCheckBox->IsChecked();
			return Cancel();
		}

		TArray<FFoliageBakerGeneratedAssetPath> ConflictingAssets;
		int32 RemainingMeshCount = 0;
		TWeakPtr<SWindow> ParentWindow;
		TSharedPtr<SCheckBox> ApplyToRemainingMeshesCheckBox;
		TOptional<EFoliageBakerExistingAssetPolicy> Policy;
		bool bApplyToRemainingMeshes = false;
	};

	int32 FindAvailableAssetNameVersion(
		const TArray<FFoliageBakerGeneratedAssetPath>& GeneratedAssets)
	{
		for (int32 AssetNameVersion = 1;
			AssetNameVersion < MAX_int32;
			++AssetNameVersion)
		{
			bool bVersionIsAvailable = true;
			for (const FFoliageBakerGeneratedAssetPath& Asset :
				GeneratedAssets)
			{
				if (DoesGeneratedAssetExist(
					Asset.BuildObjectPath(AssetNameVersion)))
				{
					bVersionIsAvailable = false;
					break;
				}
			}
			if (bVersionIsAvailable)
			{
				return AssetNameVersion;
			}
		}
		return INDEX_NONE;
	}

	class SFoliageBakerMeshOutputDialog final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFoliageBakerMeshOutputDialog)
		{
		}
			SLATE_ARGUMENT(const UStaticMesh*, SourceStaticMesh)
			SLATE_ARGUMENT(int32, SourceLODIndex)
			SLATE_ARGUMENT(int32, RemainingMeshCount)
			SLATE_ARGUMENT(TSharedPtr<SWindow>, ParentWindow)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			SourceStaticMesh.Reset(InArgs._SourceStaticMesh);
			SourceLODIndex = InArgs._SourceLODIndex;
			RemainingMeshCount = InArgs._RemainingMeshCount;
			ParentWindow = InArgs._ParentWindow;
			ApplyToRemainingMeshesCheckBox =
				MakeApplyToRemainingMeshesCheckBox(RemainingMeshCount);
			const int32 LastLODIndex = GetLastLODIndex();
			ReplaceLODIndex = LastLODIndex > 0 ? LastLODIndex : 0;

			ChildSlot
			[
				SNew(SBorder)
				.Padding(20.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(SourceStaticMesh
							? FText::Format(
								LOCTEXT("MeshOutputHeadingForMesh", "Configure bake output for {0}"),
								FText::FromString(SourceStaticMesh->GetName()))
							: LOCTEXT("MeshOutputHeading", "Configure bake output"))
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 14))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 6.0f, 0.0f, 14.0f)
					[
						SNew(STextBlock)
						.Text(FText::Format(
							LOCTEXT(
								"MeshOutputPrompt",
								"Source LOD: {0}    Existing LODs: {1}\nChoose where the generated proxy mesh should be written."),
							FText::AsNumber(SourceLODIndex),
							FText::AsNumber(GetLODCount())))
						.AutoWrapText(true)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SButton)
						.ContentPadding(FMargin(12.0f, 8.0f))
						.OnClicked(this, &SFoliageBakerMeshOutputDialog::ChooseSeparateMesh)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(STextBlock).Text(LOCTEXT("SeparateMeshAssetOption", "Create Separate Mesh Asset"))
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(STextBlock).Text(LOCTEXT("SeparateMeshAssetDescription", "Reuse or create the feature-specific proxy mesh asset."))
							]
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 6.0f, 0.0f, 0.0f)
					[
						SNew(SButton)
						.ContentPadding(FMargin(12.0f, 8.0f))
						.OnClicked(this, &SFoliageBakerMeshOutputDialog::ChooseAddLOD)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(STextBlock).Text(LOCTEXT("AddToSourceMeshLODsOption", "Add To Source Mesh LODs"))
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(STextBlock).Text(LOCTEXT("AddToSourceMeshLODsDescription", "Reuse the previously generated feature LOD or append a new LOD."))
							]
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 6.0f, 0.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						[
							SNew(SButton)
							.ContentPadding(FMargin(12.0f, 8.0f))
							.IsEnabled(this, &SFoliageBakerMeshOutputDialog::CanReplaceSelectedLOD)
							.OnClicked(this, &SFoliageBakerMeshOutputDialog::ChooseReplaceLOD)
							[
								SNew(STextBlock).Text(LOCTEXT("ReplaceLODOption", "Replace LOD"))
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(8.0f, 0.0f, 0.0f, 0.0f)
						.VAlign(VAlign_Center)
						[
							SNew(SBox)
							.WidthOverride(90.0f)
							[
								SNew(SNumericEntryBox<int32>)
								.MinValue(FMath::Clamp(SourceLODIndex + 1, 0, FMath::Max(GetLastLODIndex(), 0)))
								.MaxValue(FMath::Max(GetLastLODIndex(), 0))
								.MinSliderValue(FMath::Clamp(SourceLODIndex + 1, 0, FMath::Max(GetLastLODIndex(), 0)))
								.MaxSliderValue(FMath::Max(GetLastLODIndex(), 0))
								.Value(this, &SFoliageBakerMeshOutputDialog::GetReplaceLODIndex)
								.OnValueChanged(this, &SFoliageBakerMeshOutputDialog::SetReplaceLODIndex)
							]
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 6.0f, 0.0f, 0.0f)
					[
						SNew(SButton)
						.ContentPadding(FMargin(12.0f, 8.0f))
						.IsEnabled(this, &SFoliageBakerMeshOutputDialog::CanReplaceLastLOD)
						.ToolTipText(this, &SFoliageBakerMeshOutputDialog::GetReplaceLastLODToolTip)
						.OnClicked(this, &SFoliageBakerMeshOutputDialog::ChooseReplaceLastLOD)
						[
							SNew(STextBlock)
							.Text(this, &SFoliageBakerMeshOutputDialog::GetReplaceLastLODText)
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 14.0f, 0.0f, 0.0f)
					[
						ApplyToRemainingMeshesCheckBox.ToSharedRef()
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 14.0f, 0.0f, 10.0f)
					[
						SNew(SSeparator)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Right)
					[
						SNew(SButton)
						.ContentPadding(FMargin(18.0f, 5.0f))
						.Text(LOCTEXT("CancelButton", "Cancel"))
						.OnClicked(this, &SFoliageBakerMeshOutputDialog::Cancel)
					]
				]
			];
		}

		TOptional<FFoliageBakerMeshOutputChoice> GetChoice() const
		{
			return Choice;
		}

		bool ShouldApplyToRemainingMeshes() const
		{
			return bApplyToRemainingMeshes;
		}

	private:
		int32 GetLODCount() const
		{
			return SourceStaticMesh ? SourceStaticMesh->GetNumSourceModels() : 0;
		}

		int32 GetLastLODIndex() const
		{
			return GetLODCount() - 1;
		}

		bool CanReplaceLOD(const int32 LODIndex) const
		{
			return SourceStaticMesh
				&& SourceStaticMesh->IsSourceModelValid(LODIndex)
				&& LODIndex > SourceLODIndex;
		}

		bool CanReplaceSelectedLOD() const
		{
			return CanReplaceLOD(ReplaceLODIndex);
		}

		bool CanReplaceLastLOD() const
		{
			const int32 LastLODIndex = GetLastLODIndex();
			return LastLODIndex > 0 && CanReplaceLOD(LastLODIndex);
		}

		TOptional<int32> GetReplaceLODIndex() const
		{
			return ReplaceLODIndex;
		}

		void SetReplaceLODIndex(const int32 Value)
		{
			ReplaceLODIndex = Value;
		}

		FText GetReplaceLastLODText() const
		{
			const int32 LastLODIndex = GetLastLODIndex();
			return LastLODIndex >= 0
				? FText::Format(
					LOCTEXT("ReplaceLastLODOptionWithIndex", "Replace Last LOD (LOD{0})"),
					FText::AsNumber(LastLODIndex))
				: LOCTEXT("ReplaceLastLODOption", "Replace Last LOD");
		}

		FText GetReplaceLastLODToolTip() const
		{
			const int32 LastLODIndex = GetLastLODIndex();
			if (LastLODIndex <= 0)
			{
				return LOCTEXT("ReplaceLastLODOnlyLOD0", "Unavailable because the source mesh only has LOD0.");
			}
			if (LastLODIndex == SourceLODIndex)
			{
				return LOCTEXT("ReplaceLastLODIsSourceLOD", "Unavailable because the last LOD is the selected source LOD.");
			}
			return FText::Format(
				LOCTEXT("ReplaceLastLODTooltip", "Replace the existing last source LOD, LOD{0}."),
				FText::AsNumber(LastLODIndex));
		}

		FReply ChooseSeparateMesh()
		{
			FFoliageBakerMeshOutputChoice SeparateMeshChoice;
			SeparateMeshChoice.OutputMode =
				EFoliageBakerMeshAssetOutputMode::SeparateMeshAsset;
			return Confirm(SeparateMeshChoice);
		}

		FReply ChooseAddLOD()
		{
			FFoliageBakerMeshOutputChoice AddLODChoice;
			AddLODChoice.OutputMode =
				EFoliageBakerMeshAssetOutputMode::AddToSourceMeshLOD;
			return Confirm(AddLODChoice);
		}

		FReply ChooseReplaceLOD()
		{
			FFoliageBakerMeshOutputChoice ReplaceLODChoice;
			ReplaceLODChoice.OutputMode =
				EFoliageBakerMeshAssetOutputMode::ReplaceSourceMeshLOD;
			ReplaceLODChoice.ReplaceLODIndex = ReplaceLODIndex;
			return Confirm(ReplaceLODChoice);
		}

		FReply ChooseReplaceLastLOD()
		{
			FFoliageBakerMeshOutputChoice ReplaceLastLODChoice;
			ReplaceLastLODChoice.OutputMode =
				EFoliageBakerMeshAssetOutputMode::ReplaceSourceMeshLOD;
			ReplaceLastLODChoice.bReplaceLastLOD = true;
			return Confirm(ReplaceLastLODChoice);
		}

		FReply Cancel()
		{
			if (ParentWindow.IsValid())
			{
				ParentWindow.Pin()->RequestDestroyWindow();
			}
			return FReply::Handled();
		}

		FReply Confirm(const FFoliageBakerMeshOutputChoice& ConfirmedChoice)
		{
			Choice = ConfirmedChoice;
			bApplyToRemainingMeshes = RemainingMeshCount > 0
				&& ApplyToRemainingMeshesCheckBox->IsChecked();
			return Cancel();
		}

		TStrongObjectPtr<const UStaticMesh> SourceStaticMesh;
		int32 SourceLODIndex = 0;
		int32 ReplaceLODIndex = 0;
		int32 RemainingMeshCount = 0;
		TWeakPtr<SWindow> ParentWindow;
		TSharedPtr<SCheckBox> ApplyToRemainingMeshesCheckBox;
		TOptional<FFoliageBakerMeshOutputChoice> Choice;
		bool bApplyToRemainingMeshes = false;
	};
}

FFoliageBakerMeshOutputSelection FFoliageBakerMeshOutputChoice::ResolveForMesh(
	const UStaticMesh& SourceStaticMesh) const
{
	FFoliageBakerMeshOutputSelection Selection;
	Selection.OutputMode = OutputMode;
	Selection.ReplaceLODIndex = bReplaceLastLOD
		? SourceStaticMesh.GetNumSourceModels() - 1
		: ReplaceLODIndex;
	return Selection;
}

TOptional<FFoliageBakerMeshOutputSelection> FFoliageBakerMeshOutputDialog::SelectForMesh(
	const UStaticMesh& SourceStaticMesh,
	const int32 SourceLODIndex,
	const int32 RemainingMeshCount,
	TOptional<FFoliageBakerMeshOutputChoice>& InOutBatchChoice)
{
	if (InOutBatchChoice.IsSet())
	{
		return InOutBatchChoice.GetValue().ResolveForMesh(SourceStaticMesh);
	}
	if (!FSlateApplication::IsInitialized())
	{
		return TOptional<FFoliageBakerMeshOutputSelection>();
	}

	const TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("MeshOutputWindowTitle", "Foliage Baker - Mesh Output"))
		.SizingRule(ESizingRule::Autosized)
		.SupportsMaximize(false)
		.SupportsMinimize(false);
	const TSharedRef<SFoliageBakerMeshOutputDialog> Dialog = SNew(SFoliageBakerMeshOutputDialog)
		.SourceStaticMesh(&SourceStaticMesh)
		.SourceLODIndex(SourceLODIndex)
		.RemainingMeshCount(RemainingMeshCount)
		.ParentWindow(Window);
	Window->SetContent(Dialog);
	FSlateApplication::Get().AddModalWindow(
		Window,
		FSlateApplication::Get().GetActiveTopLevelWindow(),
		false);

	const TOptional<FFoliageBakerMeshOutputChoice> Choice = Dialog->GetChoice();
	if (!Choice.IsSet())
	{
		return TOptional<FFoliageBakerMeshOutputSelection>();
	}
	if (Dialog->ShouldApplyToRemainingMeshes())
	{
		InOutBatchChoice = Choice;
	}
	return Choice.GetValue().ResolveForMesh(SourceStaticMesh);
}

TOptional<FFoliageBakerExistingAssetDecision>
FFoliageBakerExistingAssetDialog::OpenIfNeeded(
	const TArray<FFoliageBakerGeneratedAssetPath>& GeneratedAssets,
	const int32 RemainingMeshCount,
	TOptional<EFoliageBakerExistingAssetPolicy>& InOutBatchPolicy,
	FString& OutError)
{
	OutError.Reset();
	if (GeneratedAssets.IsEmpty())
	{
		OutError =
			TEXT("No generated assets were included in the output plan.");
		return TOptional<FFoliageBakerExistingAssetDecision>();
	}

	TArray<FFoliageBakerGeneratedAssetPath> ConflictingAssets;
	TMap<FName, FString> PlannedAssetLabels;
	ConflictingAssets.Reserve(GeneratedAssets.Num());
	for (const FFoliageBakerGeneratedAssetPath& Asset : GeneratedAssets)
	{
		const FString ObjectPath = Asset.BuildObjectPath();
		if (ObjectPath.IsEmpty())
		{
			OutError =
				TEXT("The generated asset plan contains an empty object path.");
			return TOptional<FFoliageBakerExistingAssetDecision>();
		}

		const FString DisplayLabel = Asset.DisplayName.IsEmpty()
			? ObjectPath
			: Asset.DisplayName;
		const FName ObjectPathName(*ObjectPath);
		if (PlannedAssetLabels.Contains(ObjectPathName))
		{
			const FString& ExistingLabel =
				PlannedAssetLabels.FindChecked(ObjectPathName);
			OutError = FString::Printf(
				TEXT("Generated outputs '%s' and '%s' resolve to the same asset path: %s. Use distinct prefixes or suffixes."),
				*ExistingLabel,
				*DisplayLabel,
				*ObjectPath);
			return TOptional<FFoliageBakerExistingAssetDecision>();
		}
		PlannedAssetLabels.Add(ObjectPathName, DisplayLabel);

		if (DoesGeneratedAssetExist(ObjectPath))
		{
			ConflictingAssets.Add(Asset);
		}
	}

	if (ConflictingAssets.IsEmpty())
	{
		return FFoliageBakerExistingAssetDecision{
			EFoliageBakerExistingAssetPolicy::CreateOnly,
			0};
	}

	TOptional<EFoliageBakerExistingAssetPolicy> Policy = InOutBatchPolicy;
	if (!Policy.IsSet())
	{
		if (!FSlateApplication::IsInitialized())
		{
			return TOptional<FFoliageBakerExistingAssetDecision>();
		}

		const TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(LOCTEXT("ExistingAssetsWindowTitle", "Foliage Baker - Existing Assets"))
			.SizingRule(ESizingRule::Autosized)
			.SupportsMaximize(false)
			.SupportsMinimize(false);
		const TSharedRef<SFoliageBakerExistingAssetDialog> Dialog =
			SNew(SFoliageBakerExistingAssetDialog)
				.ConflictingAssets(MoveTemp(ConflictingAssets))
				.RemainingMeshCount(RemainingMeshCount)
				.ParentWindow(Window);
		Window->SetContent(Dialog);
		FSlateApplication::Get().AddModalWindow(
			Window,
			FSlateApplication::Get().GetActiveTopLevelWindow(),
			false);

		Policy = Dialog->GetPolicy();
		if (!Policy.IsSet())
		{
			return TOptional<FFoliageBakerExistingAssetDecision>();
		}
		if (Dialog->ShouldApplyToRemainingMeshes())
		{
			InOutBatchPolicy = Policy;
		}
	}
	if (Policy.GetValue()
		== EFoliageBakerExistingAssetPolicy::ReuseOrCreate)
	{
		return FFoliageBakerExistingAssetDecision{
			EFoliageBakerExistingAssetPolicy::ReuseOrCreate,
			0};
	}

	const int32 AssetNameVersion =
		FindAvailableAssetNameVersion(GeneratedAssets);
	if (AssetNameVersion == INDEX_NONE)
	{
		OutError =
			TEXT("Could not find an available shared name for the generated asset set.");
		return TOptional<FFoliageBakerExistingAssetDecision>();
	}
	return FFoliageBakerExistingAssetDecision{
		EFoliageBakerExistingAssetPolicy::CreateUnique,
		AssetNameVersion};
}

#undef LOCTEXT_NAMESPACE
