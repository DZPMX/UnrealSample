#include "FoliageBakerDataBakePanel.h"

#include "AssetRegistry/AssetData.h"
#include "Engine/StaticMesh.h"
#include "FoliageBakerFeatureTool.h"
#include "FoliageBakerLeafUVPreview.h"
#include "FoliageBakerToolChrome.h"
#include "FoliageBakerTreeHierarchyBaker.h"
#include "FoliageBakerTreeHierarchyPreview.h"
#include "FoliageBakerTreeHierarchySettings.h"
#include "Misc/ScopedSlowTask.h"
#include "PropertyCustomizationHelpers.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateColor.h"
#include "UObject/ObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STreeView.h"

#define LOCTEXT_NAMESPACE "SFoliageBakerDataBakePanel"

namespace
{
	constexpr int32 MaxDataBakeSourceLODIndex = 7;
	// Range of Voxel Resolution. Below it the skeleton loses thin branches;
	// above it the voxel grid no longer fits common graphics memory.
	constexpr int32 MinDataBakeVoxelResolution = 800;
	constexpr int32 MaxDataBakeVoxelResolution = 1000;
}

void SFoliageBakerDataBakePanel::Construct(const FArguments& InArgs)
{
	DataBakeSettings = InArgs._Settings;
	DataBakeSettings->SourceStaticMesh = nullptr;

	SAssignNew(DataBakePreview, SFoliageBakerTreeHierarchyPreview);
	const TWeakPtr<SFoliageBakerTreeHierarchyPreview> WeakDataBakePreview =
		DataBakePreview;
	SAssignNew(DataBakeLeafUVPreview, SFoliageBakerLeafUVPreview)
		.OnResolvedLeavesChanged_Lambda(
			[WeakDataBakePreview](
				const TArray<FFoliageBakerResolvedLeafCluster>& ResolvedLeaves)
			{
				if (const TSharedPtr<SFoliageBakerTreeHierarchyPreview> Preview =
					WeakDataBakePreview.Pin())
				{
					Preview->SetResolvedLeaves(ResolvedLeaves);
				}
			})
		.OnLeafMaterialChanged_Lambda(
			[this](const int32 LeafMaterialIndex)
			{
				HandleDataBakeLeafMaterialChanged(LeafMaterialIndex);
			});

	ChildSlot
	[
		SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(12.0f, 0.0f, 12.0f, 8.0f)
			[
				FoliageBakerToolChrome::MakeCard(
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							FoliageBakerToolChrome::MakeTitle(LOCTEXT(
								"TreeHierarchyDataBakeTitle",
								"Data Bake"))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							FoliageBakerToolChrome::MakeCountBadge(
								LOCTEXT(
									"TreeHierarchySingleMeshMode",
									"Single mesh"),
								false)
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 10.0f, 0.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						.Padding(0.0f, 0.0f, 12.0f, 0.0f)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(0.0f, 0.0f, 8.0f, 0.0f)
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(LOCTEXT(
									"TreeHierarchySourceMeshLabel",
									"Static Mesh"))
								.ColorAndOpacity(FSlateColor::UseSubduedForeground())
								.TextStyle(FAppStyle::Get(), "SmallText")
							]
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							[
								SNew(SObjectPropertyEntryBox)
								.AllowedClass(UStaticMesh::StaticClass())
								.AllowClear(true)
								.DisplayUseSelected(true)
								.DisplayBrowse(true)
								.DisplayCompactSize(true)
								.DisplayThumbnail(false)
								.ObjectPath_Lambda(
									[this]()
									{
										return DataBakeSettings.IsValid()
											&& DataBakeSettings->SourceStaticMesh
											? DataBakeSettings->SourceStaticMesh->GetPathName()
											: FString();
									})
								.OnObjectChanged_Lambda(
									[this](const FAssetData& AssetData)
									{
										const TObjectPtr<UStaticMesh> SourceStaticMesh =
											Cast<UStaticMesh>(AssetData.GetAsset());
										DataBakeSettings->SourceStaticMesh = SourceStaticMesh;
										RefreshDataBakeSourceInput();
									})
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(0.0f, 0.0f, 6.0f, 0.0f)
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(LOCTEXT(
									"TreeHierarchySourceLODLabel",
									"LOD"))
								.ColorAndOpacity(FSlateColor::UseSubduedForeground())
								.TextStyle(FAppStyle::Get(), "SmallText")
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SNew(SBox)
								.WidthOverride(72.0f)
								[
									SNew(SNumericEntryBox<int32>)
									.AllowSpin(true)
									.MinValue(0)
									.MaxValue(MaxDataBakeSourceLODIndex)
									.MinSliderValue(0)
									.MaxSliderValue(MaxDataBakeSourceLODIndex)
									.Value_Lambda(
										[this]() -> TOptional<int32>
										{
											return DataBakeSettings.IsValid()
												? TOptional<int32>(DataBakeSettings->SourceLODIndex)
												: TOptional<int32>();
										})
									.OnValueCommitted_Lambda(
										[this](
											const int32 SourceLODIndex,
											const ETextCommit::Type CommitType)
										{
											(void)CommitType;
											DataBakeSettings->SourceLODIndex = FMath::Clamp(
												SourceLODIndex,
												0,
												MaxDataBakeSourceLODIndex);
											RefreshDataBakeSourceInput();
										})
								]
							]
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 10.0f, 0.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.0f, 0.0f, 8.0f, 0.0f)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("TreeHierarchyVoxelResolutionLabel", "Voxel Resolution"))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.TextStyle(FAppStyle::Get(), "SmallText")
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBox)
							.WidthOverride(88.0f)
							[
								SNew(SNumericEntryBox<int32>)
								.AllowSpin(true)
								.MinValue(MinDataBakeVoxelResolution)
								.MaxValue(MaxDataBakeVoxelResolution)
								.MinSliderValue(MinDataBakeVoxelResolution)
								.MaxSliderValue(MaxDataBakeVoxelResolution)
								.ToolTipText(LOCTEXT(
									"TreeHierarchyVoxelResolutionTooltip",
									"Cells along the longest wood bounds dimension. Higher values increase detail and memory use. Changing this value clears the hierarchy and resolved leaves."))
								.Value_Lambda(
									[this]() -> TOptional<int32>
									{
										return DataBakeSettings.IsValid()
											? TOptional<int32>(DataBakeSettings->VoxelResolution)
											: TOptional<int32>();
									})
								.OnValueCommitted_Lambda(
									[this](
										const int32 VoxelResolution,
										const ETextCommit::Type CommitType)
									{
										(void)CommitType;
										const int32 NewVoxelResolution = FMath::Clamp(
											VoxelResolution,
											MinDataBakeVoxelResolution,
											MaxDataBakeVoxelResolution);
										if (DataBakeSettings->VoxelResolution != NewVoxelResolution)
										{
											DataBakeSettings->VoxelResolution = NewVoxelResolution;
											ClearTreeHierarchyAnalysis();
										}
									})
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(20.0f, 0.0f, 8.0f, 0.0f)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("TreeHierarchyPivotHierarchyLabel", "Pivot Hierarchy"))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.TextStyle(FAppStyle::Get(), "SmallText")
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(SSegmentedControl<EFoliageBakerPivotHierarchy>)
							.Value_Lambda(
								[this]()
								{
									return DataBakeSettings.IsValid()
										? DataBakeSettings->PivotHierarchy
										: EFoliageBakerPivotHierarchy::ThreeLevels;
								})
							.OnValueChanged_Lambda(
								[this](const EFoliageBakerPivotHierarchy NewPivotHierarchy)
								{
									DataBakeSettings->PivotHierarchy = NewPivotHierarchy;
									FFoliageBakerFeatureTool::SaveSettings(*DataBakeSettings);
								})
							+ SSegmentedControl<EFoliageBakerPivotHierarchy>::Slot(
								EFoliageBakerPivotHierarchy::ThreeLevels)
							.Text(LOCTEXT("TreeHierarchyThreeLevels", "3 Levels"))
							.ToolTip(LOCTEXT(
								"TreeHierarchyThreeLevelsTooltip",
								"Trunk / Branch / Leaf. Analyze Hierarchy groups all non-trunk descendants into one Branch level. Applied the next time Analyze Hierarchy runs."))
							+ SSegmentedControl<EFoliageBakerPivotHierarchy>::Slot(
								EFoliageBakerPivotHierarchy::FourLevels)
							.Text(LOCTEXT("TreeHierarchyFourLevels", "4 Levels"))
							.ToolTip(LOCTEXT(
								"TreeHierarchyFourLevelsTooltip",
								"Trunk / Branch / Subbranch / Leaf. Analyze Hierarchy separates one Subbranch level before Leaf bones. Applied the next time Analyze Hierarchy runs."))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(20.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(SButton)
							.Text(LOCTEXT("ResetDataBakeParametersButton", "Reset Parameters"))
							.ToolTipText(LOCTEXT(
								"ResetDataBakeParametersTooltip",
								"Restore Pivot Hierarchy and Voxel Resolution to their default values and save that. The source mesh, its LOD and the leaf annotations are not changed. Undo with Ctrl+Z."))
							.OnClicked_Lambda(
								[this]()
								{
									ResetParameters();
									return FReply::Handled();
								})
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 12.0f, 0.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.Padding(0.0f, 0.0f, 6.0f, 0.0f)
						[
							FoliageBakerToolChrome::MakeStepButton(
								1,
								LOCTEXT("AnalyzeTreeHierarchyButton", "Analyze Hierarchy"),
								LOCTEXT(
									"AnalyzeTreeHierarchyTooltip",
									"Analyze trunk and branch geometry after excluding the selected Leaf Material Section. The Static Mesh asset is not modified."),
								FOnClicked::CreateLambda(
									[this]()
									{
										AnalyzeTreeHierarchy();
										return FReply::Handled();
									}),
								TAttribute<bool>::CreateLambda(
									[this]()
									{
										return CanAnalyzeTreeHierarchy();
									}))
						]
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.Padding(6.0f, 0.0f)
						[
							FoliageBakerToolChrome::MakeStepButton(
								2,
								LOCTEXT("ResolveDataBakeLeafOwnershipButton", "Resolve Leaves"),
								LOCTEXT(
									"ResolveDataBakeLeafOwnershipTooltip",
									"Resolve complete UV0 Pivot/Tip templates onto physical leaf geometry and assign each leaf record to its nearest analyzed trunk or branch surface. Bake Wind Data runs this step itself when the annotations changed."),
								FOnClicked::CreateLambda(
									[this]()
									{
										ResolveDataBakeLeafOwnership();
										return FReply::Handled();
									}),
								TAttribute<bool>::CreateLambda(
									[this]()
									{
										return CanResolveDataBakeLeafOwnership();
									}))
						]
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.Padding(6.0f, 0.0f, 0.0f, 0.0f)
						[
							FoliageBakerToolChrome::MakeStepButton(
								3,
								LOCTEXT("BakeWindDataButton", "Bake Wind Data"),
								LOCTEXT(
									"BakeWindDataTooltip",
									"Write bone texel centers to UV1 and create the linked PivPos/PivAxis data textures beside the selected Static Mesh. Leaf ownership is resolved first when the annotations changed since the last Resolve Leaves."),
								FOnClicked::CreateLambda(
									[this]()
									{
										BakeWindData(
											TOptional<EFoliageBakerAssetIssueResponse>());
										return FReply::Handled();
									}),
								TAttribute<bool>::CreateLambda(
									[this]()
									{
										return CanBakeWindData();
									}),
								true)
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 8.0f, 0.0f, 0.0f)
					[
						FoliageBakerToolChrome::MakeMuted(
							TAttribute<FText>::CreateLambda(
								[this]() { return GetWorkflowHint(); }))
					],
					FMargin(14.0f, 12.0f))
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			.Padding(12.0f, 0.0f, 12.0f, 12.0f)
			[
				SNew(SSplitter)
				.Orientation(Orient_Horizontal)
				.PhysicalSplitterHandleSize(4.0f)
				+ SSplitter::Slot()
				.Value(0.55f)
				.MinSize(420.0f)
				[
					FoliageBakerToolChrome::MakeCard(
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							FoliageBakerToolChrome::MakeSectionHeader(
								LOCTEXT("TreeHierarchyPreviewTitle", "Hierarchy"),
								LOCTEXT(
									"TreeHierarchyPreviewSubtitle",
									"Trunk, branches, and resolved leaf axes"),
								SNew(SCheckBox)
								.IsChecked(ECheckBoxState::Checked)
								.ToolTipText(LOCTEXT(
									"TreeHierarchyShowDebugTooltip",
									"Show trunk, branch, and selected leaf-axis debug drawing."))
								.OnCheckStateChanged_Lambda(
									[WeakDataBakePreview](const ECheckBoxState NewState)
									{
										if (const TSharedPtr<SFoliageBakerTreeHierarchyPreview> Preview =
											WeakDataBakePreview.Pin())
										{
											Preview->SetDebugDrawingEnabled(
												NewState == ECheckBoxState::Checked);
										}
									})
								[
									SNew(STextBlock)
									.Text(LOCTEXT(
										"TreeHierarchyShowDebug",
										"Debug"))
								])
						]
						+ SVerticalBox::Slot()
						.FillHeight(1.0f)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(6.0f, 0.0f, 4.0f, 6.0f)
							[
								SNew(SBox)
								.WidthOverride(200.0f)
								[
									SNew(SVerticalBox)
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(2.0f, 2.0f, 2.0f, 4.0f)
									[
										SNew(SVerticalBox)
										+ SVerticalBox::Slot()
										.AutoHeight()
										[
											FoliageBakerToolChrome::MakeTitle(LOCTEXT(
												"TreeHierarchyBranchListTitle",
												"Branches"))
										]
										+ SVerticalBox::Slot()
										.AutoHeight()
										.Padding(0.0f, 2.0f, 0.0f, 0.0f)
										[
											FoliageBakerToolChrome::MakeMuted(LOCTEXT(
												"TreeHierarchyBranchListHint",
												"Ctrl / Shift: multi-select"))
										]
									]
									+ SVerticalBox::Slot()
									.FillHeight(1.0f)
									[
										FoliageBakerToolChrome::MakeRecessedPanel(
											SAssignNew(
												DataBakeBranchList,
												STreeView<TSharedPtr<int32>>)
											.TreeItemsSource(&DataBakeBranchOptions)
											.OnGetChildren_Lambda(
												[this](
													const TSharedPtr<int32> BranchID,
													TArray<TSharedPtr<int32>>& OutChildren)
												{
													if (BranchID.IsValid()
														&& DataBakeBranchChildren.Contains(*BranchID))
													{
														OutChildren = DataBakeBranchChildren.FindChecked(*BranchID);
													}
												})
											.SelectionMode(ESelectionMode::Multi)
											.OnGenerateRow_Lambda(
												[](
													const TSharedPtr<int32> BranchID,
													const TSharedRef<STableViewBase>& OwnerTable)
												{
													return SNew(
														STableRow<TSharedPtr<int32>>,
														OwnerTable)
													[
														SNew(STextBlock)
														.Text(BranchID.IsValid()
															? (*BranchID == INDEX_NONE
																? LOCTEXT("TreeHierarchyTrunkOption", "Trunk")
																: FText::Format(
																LOCTEXT(
																	"TreeHierarchyBranchOption",
																	"Branch ID {0}"),
																FText::AsNumber(*BranchID)))
															: FText::GetEmpty())
													];
												})
											.OnSelectionChanged_Lambda(
												[this](
													const TSharedPtr<int32> BranchID,
													const ESelectInfo::Type SelectionType)
												{
													(void)BranchID;
													(void)SelectionType;
													RefreshDataBakeBranchSelection();
												}))
									]
								]
							]
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							[
								DataBakePreview.ToSharedRef()
							]
						]
					,
					FMargin(0.0f))
				]
				+ SSplitter::Slot()
				.Value(0.45f)
				.MinSize(420.0f)
				[
					FoliageBakerToolChrome::MakeCard(
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							FoliageBakerToolChrome::MakeSectionHeader(
								LOCTEXT("LeafUVPreviewTitle", "Leaf UV & Ownership"),
								LOCTEXT(
									"LeafUVPreviewSubtitle",
									"UV0 templates  ·  Pivot / Tip  ·  Parent Branch"))
						]
						+ SVerticalBox::Slot()
						.FillHeight(1.0f)
						[
							DataBakeLeafUVPreview.ToSharedRef()
						],
						FMargin(0.0f))
				]
			]
	];
}

void SFoliageBakerDataBakePanel::SetSource(
	UStaticMesh& StaticMesh,
	const int32 SourceLODIndex)
{
	DataBakeSettings->SourceStaticMesh = &StaticMesh;
	DataBakeSettings->SourceLODIndex = FMath::Clamp(
		SourceLODIndex,
		0,
		MaxDataBakeSourceLODIndex);
	RefreshDataBakeSourceInput();
}

TSharedPtr<SFoliageBakerLeafUVPreview>
SFoliageBakerDataBakePanel::GetLeafUVPreview() const
{
	return DataBakeLeafUVPreview;
}

FText SFoliageBakerDataBakePanel::GetAnalyzeBlocker() const
{
	if (!DataBakeSettings.IsValid()
		|| DataBakeSettings->SourceStaticMesh == nullptr)
	{
		return LOCTEXT(
			"DataBakeNeedsStaticMesh",
			"Choose a Static Mesh.");
	}
	if (!DataBakeLeafUVPreview.IsValid()
		|| DataBakeLeafUVPreview->GetSelectedMaterialIndex() == INDEX_NONE)
	{
		return LOCTEXT(
			"DataBakeNeedsLeafMaterial",
			"Select the Leaf Material Section in the Leaf UV panel.");
	}
	return FText::GetEmpty();
}

FText SFoliageBakerDataBakePanel::GetBakeBlocker() const
{
	const FText AnalyzeBlocker = GetAnalyzeBlocker();
	if (!AnalyzeBlocker.IsEmpty())
	{
		return AnalyzeBlocker;
	}
	if (DataBakePreviewData.IsValid()
		&& !FFoliageBakerTreeHierarchyBaker::IsAnalysisCurrent(
			*DataBakePreviewData))
	{
		return LOCTEXT(
			"DataBakeAnalysisOutdated",
			"The Static Mesh changed after Analyze Hierarchy. Run Analyze Hierarchy again.");
	}
	if (!CanBakeWindData())
	{
		return LOCTEXT(
			"DataBakeNeedsAnalysis",
			"Run Analyze Hierarchy for this Static Mesh and LOD.");
	}
	return FText::GetEmpty();
}

FText SFoliageBakerDataBakePanel::GetWorkflowHint() const
{
	const FText BakeBlocker = GetBakeBlocker();
	return BakeBlocker.IsEmpty()
		? LOCTEXT(
			"DataBakeReadyHint",
			"Mark UV0 Pivot/Tip templates in the Leaf UV panel, then Bake Wind Data.")
		: BakeBlocker;
}

bool SFoliageBakerDataBakePanel::CanAnalyzeTreeHierarchy() const
{
	return DataBakeSettings.IsValid()
		&& DataBakeLeafUVPreview.IsValid()
		&& DataBakeLeafUVPreview->GetSelectedMaterialIndex() != INDEX_NONE
		&& DataBakeSettings->SourceStaticMesh != nullptr;
}

FFoliageBakerDataBakeStepResult SFoliageBakerDataBakePanel::AnalyzeTreeHierarchy()
{
	FFoliageBakerDataBakeStepResult StepResult;
	if (!CanAnalyzeTreeHierarchy())
	{
		StepResult.Report = GetAnalyzeBlocker().ToString();
		return StepResult;
	}
	const TStrongObjectPtr<UStaticMesh> StaticMesh(
		DataBakeSettings->SourceStaticMesh.Get());

	const bool bGenerateSubbranches =
		DataBakeSettings->PivotHierarchy
			== EFoliageBakerPivotHierarchy::FourLevels;
	const int32 LeafMaterialIndex =
		DataBakeLeafUVPreview->GetSelectedMaterialIndex();
	// The entry box clamps what the user types. A value set on the settings
	// object directly, as a script does, is brought into range here.
	DataBakeSettings->VoxelResolution = FMath::Clamp(
		DataBakeSettings->VoxelResolution,
		MinDataBakeVoxelResolution,
		MaxDataBakeVoxelResolution);
	ClearTreeHierarchyAnalysis();

	FFoliageBakerTreeHierarchyAnalysisResult Result;
	{
		FScopedSlowTask SlowTask(
			1.0f,
			LOCTEXT(
				"AnalyzeTreeHierarchySlowTask",
				"Analyzing trunk and branch hierarchy..."));
		SlowTask.MakeDialog();
		SlowTask.EnterProgressFrame(
			1.0f,
			FText::FromString(StaticMesh->GetName()));
		Result = FFoliageBakerTreeHierarchyBaker::Analyze(
			*StaticMesh,
			DataBakeSettings->SourceLODIndex,
			LeafMaterialIndex,
			DataBakeSettings->VoxelResolution,
			bGenerateSubbranches);
	}
	if (Result.bSucceeded && Result.PreviewData.IsValid())
	{
		DataBakePreviewData = Result.PreviewData;
		RefreshDataBakeBranchOptions();
		if (DataBakePreview.IsValid())
		{
			DataBakePreview->SetPreviewData(Result.PreviewData);
		}
		if (DataBakeLeafUVPreview.IsValid())
		{
			DataBakeLeafUVPreview->SetPreviewData(Result.PreviewData);
		}
	}

	TArray<TSharedRef<FTokenizedMessage>> ResultMessages;
	ResultMessages.Add(FFoliageBakerFeatureTool::MakeMeshResultMessage(
		Result.bSucceeded ? EMessageSeverity::Info : EMessageSeverity::Error,
		*StaticMesh,
		FFoliageBakerFeatureTool::MakeReportDetailText(
			*StaticMesh,
			Result.Report)));
	if (!Result.Warning.IsEmpty())
	{
		ResultMessages.Add(FFoliageBakerFeatureTool::MakeMeshResultMessage(
			EMessageSeverity::Warning,
			*StaticMesh,
			FText::FromString(Result.Warning)));
	}
	FFoliageBakerFeatureTool::PublishResults(
		LOCTEXT("AnalyzeTreeHierarchyResultPage", "Hierarchy analysis"),
		ResultMessages,
		FText::Format(
			Result.bSucceeded
				? LOCTEXT(
					"AnalyzeTreeHierarchySucceeded",
					"Hierarchy analysis finished for {0}. No asset data was written.")
				: LOCTEXT(
					"AnalyzeTreeHierarchyFailed",
					"Hierarchy analysis failed for {0}."),
			FText::FromString(StaticMesh->GetName())));
	StepResult.bSucceeded = DataBakePreviewData.IsValid();
	StepResult.Report = Result.Report;
	return StepResult;
}

bool SFoliageBakerDataBakePanel::CanResolveDataBakeLeafOwnership() const
{
	return DataBakeLeafUVPreview.IsValid()
		&& DataBakeLeafUVPreview->CanResolveLeafOwnership();
}

FFoliageBakerDataBakeStepResult SFoliageBakerDataBakePanel::ResolveDataBakeLeafOwnership()
{
	FFoliageBakerDataBakeStepResult StepResult;
	if (!CanResolveDataBakeLeafOwnership())
	{
		StepResult.Report = GetBakeBlocker().ToString();
		return StepResult;
	}
	DataBakeLeafUVPreview->ResolveLeafOwnership();
	StepResult.bSucceeded = DataBakeLeafUVPreview->HasResolvedLeafOwnership();
	StepResult.Report = DataBakeLeafUVPreview->GetStatusText().ToString();
	return StepResult;
}

bool SFoliageBakerDataBakePanel::CanBakeWindData() const
{
	return DataBakeSettings.IsValid()
		&& DataBakeSettings->SourceStaticMesh != nullptr
		&& DataBakePreviewData.IsValid()
		&& DataBakePreviewData->SourceStaticMesh.Get()
			== DataBakeSettings->SourceStaticMesh.Get()
		&& DataBakePreviewData->SourceLODIndex
			== DataBakeSettings->SourceLODIndex
		&& FFoliageBakerTreeHierarchyBaker::IsAnalysisCurrent(
			*DataBakePreviewData)
		&& DataBakeLeafUVPreview.IsValid()
		&& DataBakeLeafUVPreview->CanResolveLeafOwnership();
}

FFoliageBakerDataBakeStepResult SFoliageBakerDataBakePanel::BakeWindData(
	const TOptional<EFoliageBakerAssetIssueResponse>& AssetIssueResponse)
{
	FFoliageBakerDataBakeStepResult StepResult;
	if (!CanBakeWindData())
	{
		StepResult.Report = GetBakeBlocker().ToString();
		return StepResult;
	}

	const TStrongObjectPtr<UStaticMesh> StaticMesh(
		DataBakeSettings->SourceStaticMesh.Get());
	const FText ResultLogPage =
		LOCTEXT("BakeWindDataResultPage", "Wind Data bake");

	// The asset pre-check comes first: the source mesh is checked before
	// anything is resolved or written.
	const TArray<TStrongObjectPtr<UStaticMesh>> SourceStaticMeshes = {
		StaticMesh
	};
	const FFoliageBakerAssetPrecheckOutcome Precheck =
		FFoliageBakerAssetPrecheck::RunBeforeBake(
			SourceStaticMeshes,
			AssetIssueResponse);
	if (Precheck.bCancelled)
	{
		// The user closed the pre-check dialog: nothing was changed or baked.
		StepResult.Report = LOCTEXT(
			"BakeWindDataPrecheckCancelled",
			"Bake Wind Data was cancelled at the asset pre-check.").ToString();
		return StepResult;
	}
	TArray<TSharedRef<FTokenizedMessage>> ResultMessages;
	for (const FFoliageBakerAssetIssue& FixedIssue : Precheck.FixedIssues)
	{
		ResultMessages.Add(FFoliageBakerFeatureTool::MakeMeshResultMessage(
			EMessageSeverity::Info,
			*StaticMesh,
			FText::Format(
				LOCTEXT(
					"BakeWindDataAssetIssueFixed",
					"asset pre-check applied a fix: {0}"),
				FixedIssue.Fix)));
	}
	const FString RemainingIssueDescription =
		FFoliageBakerAssetPrecheck::DescribeIssues(
			Precheck.RemainingIssues,
			*StaticMesh);
	if (!RemainingIssueDescription.IsEmpty())
	{
		StepResult.Report = FString::Printf(
			TEXT("failed: asset pre-check: %s"),
			*RemainingIssueDescription);
		ResultMessages.Add(FFoliageBakerFeatureTool::MakeMeshResultMessage(
			EMessageSeverity::Error,
			*StaticMesh,
			FText::FromString(StepResult.Report)));
		FFoliageBakerFeatureTool::PublishResults(
			ResultLogPage,
			ResultMessages,
			FText::Format(
				LOCTEXT(
					"BakeWindDataPrecheckFailed",
					"Wind Data bake did not start for {0}."),
				FText::FromString(StaticMesh->GetName())));
		return StepResult;
	}
	if (!DataBakeLeafUVPreview->HasResolvedLeafOwnership())
	{
		// The leaf annotations changed since the last Resolve Leaves. Resolve
		// them now so the bake uses what the Leaf UV panel shows.
		DataBakeLeafUVPreview->ResolveLeafOwnership();
		if (!DataBakeLeafUVPreview->HasResolvedLeafOwnership())
		{
			ResultMessages.Add(FFoliageBakerFeatureTool::MakeMeshResultMessage(
				EMessageSeverity::Error,
				*StaticMesh,
				LOCTEXT(
					"BakeWindDataResolveFailed",
					"leaf ownership could not be resolved. The Leaf UV & Ownership panel shows the reason.")));
			FFoliageBakerFeatureTool::PublishResults(
				ResultLogPage,
				ResultMessages,
				FText::Format(
					LOCTEXT(
						"BakeWindDataNotStarted",
						"Wind Data bake did not start for {0}."),
					FText::FromString(StaticMesh->GetName())));
			StepResult.Report =
				DataBakeLeafUVPreview->GetStatusText().ToString();
			return StepResult;
		}
	}

	const TSharedPtr<const FFoliageBakerTreeHierarchyPreviewData> AnalysisData =
		DataBakePreviewData;
	const TArray<FFoliageBakerResolvedLeafCluster> ResolvedLeafClusters =
		DataBakeLeafUVPreview->GetResolvedLeafClusters();
	FFoliageBakerWindDataBakeResult Result;
	{
		FScopedSlowTask SlowTask(
			1.0f,
			LOCTEXT(
				"BakeWindDataSlowTask",
				"Baking linked tree wind data..."));
		SlowTask.MakeDialog();
		SlowTask.EnterProgressFrame(
			1.0f,
			FText::FromString(StaticMesh->GetName()));
		Result = FFoliageBakerTreeHierarchyBaker::BakeWindData(
			*StaticMesh,
			DataBakeSettings->SourceLODIndex,
			*AnalysisData,
			ResolvedLeafClusters);
	}

	TArray<TStrongObjectPtr<UObject>> CreatedAssets;
	if (Result.bSucceeded)
	{
		const TArray<FString> WindDataTexturePaths = {
			Result.PivotPositionTexturePath,
			Result.PivotAxisTexturePath
		};
		for (const FString& WindDataTexturePath : WindDataTexturePaths)
		{
			TStrongObjectPtr<UObject> WindDataTexture(
				StaticLoadObject(
					UObject::StaticClass(),
					nullptr,
					*WindDataTexturePath));
			if (WindDataTexture)
			{
				CreatedAssets.Add(MoveTemp(WindDataTexture));
			}
		}
	}
	FFoliageBakerFeatureTool::SyncCreatedAssetsToContentBrowser(CreatedAssets);

	const FText MeshName = FText::FromString(StaticMesh->GetName());
	ResultMessages.Add(FFoliageBakerFeatureTool::MakeMeshResultMessage(
		Result.bSucceeded ? EMessageSeverity::Info : EMessageSeverity::Error,
		*StaticMesh,
		FFoliageBakerFeatureTool::MakeReportDetailText(
			*StaticMesh,
			Result.Report),
		CreatedAssets));
	FText NotificationText = FText::Format(
		Result.bSucceeded
			? LOCTEXT("BakeWindDataSucceeded", "Wind Data baked for {0}.")
			: LOCTEXT("BakeWindDataFailed", "Wind Data bake failed for {0}."),
		MeshName);
	const FText NotificationWithWarningFormat =
		LOCTEXT("BakeWindDataNotificationWithWarning", "{0} {1}");
	if (Result.UnassignedTriangleCount > 0)
	{
		const FText UnassignedGeometryWarning = FText::Format(
			LOCTEXT(
				"BakeWindDataUnassignedGeometryWarning",
				"{0} source triangle(s) had no hierarchy ownership and were mapped to Trunk BoneID 0."),
			FText::AsNumber(Result.UnassignedTriangleCount));
		ResultMessages.Add(FFoliageBakerFeatureTool::MakeMeshResultMessage(
			EMessageSeverity::Warning,
			*StaticMesh,
			UnassignedGeometryWarning));
		NotificationText = FText::Format(
			NotificationWithWarningFormat,
			NotificationText,
			UnassignedGeometryWarning);
	}
	if (!Result.Warning.IsEmpty())
	{
		const FText AxisRangeWarning = FText::FromString(Result.Warning);
		ResultMessages.Add(FFoliageBakerFeatureTool::MakeMeshResultMessage(
			EMessageSeverity::Warning,
			*StaticMesh,
			AxisRangeWarning));
		NotificationText = FText::Format(
			NotificationWithWarningFormat,
			NotificationText,
			AxisRangeWarning);
	}
	FFoliageBakerFeatureTool::PublishResults(
		ResultLogPage,
		ResultMessages,
		NotificationText);
	StepResult.bSucceeded = Result.bSucceeded;
	StepResult.Report = Result.Report;
	StepResult.CreatedAssets = MoveTemp(CreatedAssets);
	return StepResult;
}

void SFoliageBakerDataBakePanel::ResetParameters()
{
	const int32 PreviousVoxelResolution = DataBakeSettings->VoxelResolution;
	const FName InputPropertyNames[] = {
		GET_MEMBER_NAME_CHECKED(UFoliageBakerTreeHierarchySettings, SourceStaticMesh),
		GET_MEMBER_NAME_CHECKED(UFoliageBakerTreeHierarchySettings, SourceLODIndex)
	};
	FFoliageBakerFeatureTool::ResetSettingsToDefaults(
		*DataBakeSettings,
		InputPropertyNames);
	if (DataBakeSettings->VoxelResolution != PreviousVoxelResolution)
	{
		ClearTreeHierarchyAnalysis();
	}
}

void SFoliageBakerDataBakePanel::ClearTreeHierarchyAnalysis()
{
	DataBakePreviewData.Reset();
	RefreshDataBakeBranchOptions();
	if (DataBakePreview.IsValid())
	{
		DataBakePreview->ClearPreview();
	}
	if (DataBakeLeafUVPreview.IsValid())
	{
		DataBakeLeafUVPreview->SetPreviewData(nullptr);
	}
}

void SFoliageBakerDataBakePanel::RefreshDataBakeSourceInput()
{
	DataBakePreviewData.Reset();
	RefreshDataBakeBranchOptions();
	if (DataBakePreview.IsValid())
	{
		DataBakePreview->ClearPreview();
	}
	TWeakObjectPtr<UStaticMesh> SourceStaticMesh;
	if (DataBakeSettings.IsValid()
		&& DataBakeSettings->SourceStaticMesh)
	{
		SourceStaticMesh = DataBakeSettings->SourceStaticMesh.Get();
	}
	if (DataBakeLeafUVPreview.IsValid())
	{
		DataBakeLeafUVPreview->SetSourceMesh(
			SourceStaticMesh,
			DataBakeSettings.IsValid()
				? DataBakeSettings->SourceLODIndex
				: 0);
	}
}

void SFoliageBakerDataBakePanel::HandleDataBakeLeafMaterialChanged(
	const int32 LeafMaterialIndex)
{
	(void)LeafMaterialIndex;
	DataBakePreviewData.Reset();
	RefreshDataBakeBranchOptions();
	if (DataBakePreview.IsValid())
	{
		DataBakePreview->ClearPreview();
	}
}

void SFoliageBakerDataBakePanel::RefreshDataBakeBranchOptions()
{
	DataBakeBranchOptions.Reset();
	DataBakeBranchChildren.Reset();
	SelectedDataBakeBranchIDs.Reset();
	if (DataBakePreviewData.IsValid())
	{
		for (const FFoliageBakerTreeHierarchyPreviewBranch& Branch :
			DataBakePreviewData->Branches)
		{
			if (Branch.BranchID == INDEX_NONE)
			{
				DataBakeBranchOptions.Add(MakeShared<int32>(Branch.BranchID));
			}
			else
			{
				DataBakeBranchChildren.FindOrAdd(Branch.ParentBranchID).Add(
					MakeShared<int32>(Branch.BranchID));
			}
		}
		for (TPair<int32, TArray<TSharedPtr<int32>>>& Entry : DataBakeBranchChildren)
		{
			Entry.Value.Sort(
				[](const TSharedPtr<int32>& First, const TSharedPtr<int32>& Second)
				{
					return *First < *Second;
				});
		}
	}
	if (DataBakeBranchList.IsValid())
	{
		DataBakeBranchList->ClearSelection();
		DataBakeBranchList->ClearExpandedItems();
		DataBakeBranchList->RequestTreeRefresh();
		for (const TSharedPtr<int32>& Root : DataBakeBranchOptions)
		{
			DataBakeBranchList->SetItemExpansion(Root, true);
		}
		for (const TPair<int32, TArray<TSharedPtr<int32>>>& Entry : DataBakeBranchChildren)
		{
			for (const TSharedPtr<int32>& Branch : Entry.Value)
			{
				DataBakeBranchList->SetItemExpansion(Branch, true);
			}
		}
	}
	if (DataBakePreview.IsValid())
	{
		DataBakePreview->SetHighlightedBranchIDs(
			SelectedDataBakeBranchIDs);
	}
}

void SFoliageBakerDataBakePanel::RefreshDataBakeBranchSelection()
{
	SelectedDataBakeBranchIDs.Reset();
	if (DataBakeBranchList.IsValid())
	{
		for (const TSharedPtr<int32>& BranchID :
			DataBakeBranchList->GetSelectedItems())
		{
			if (BranchID.IsValid())
			{
				SelectedDataBakeBranchIDs.Add(*BranchID);
			}
		}
	}
	if (DataBakePreview.IsValid())
	{
		DataBakePreview->SetHighlightedBranchIDs(
			SelectedDataBakeBranchIDs);
	}
}

#undef LOCTEXT_NAMESPACE
