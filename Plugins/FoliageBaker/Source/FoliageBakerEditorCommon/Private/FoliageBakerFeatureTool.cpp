#include "FoliageBakerFeatureTool.h"
#include "FoliageBakerToolChrome.h"

#include "AssetRegistry/AssetData.h"
#include "AssetSelection.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailsViewArgs.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "IDetailCustomization.h"
#include "IDetailPropertyRow.h"
#include "IDetailsView.h"
#include "Logging/MessageLog.h"
#include "Materials/MaterialInstanceConstant.h"
#include "MessageLogInitializationOptions.h"
#include "MessageLogModule.h"
#include "Misc/PackageName.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/UObjectToken.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "FFoliageBakerFeatureTool"

namespace
{
	const FName ResultLogName(TEXT("FoliageBaker"));

	// Tallest the queue list grows inside the Source Meshes card, in Slate
	// units, before it scrolls. Keeps the feature settings below it on screen.
	constexpr float SourceMeshQueueListMaxHeight = 160.0f;

	// The details layout every Proxy Bake settings class shares: the category
	// order, and a reset arrow on each parameter.
	class FFoliageBakerSettingsDetailsCustomization final : public IDetailCustomization
	{
	public:
		static TSharedRef<IDetailCustomization> MakeInstance()
		{
			return MakeShared<FFoliageBakerSettingsDetailsCustomization>();
		}

		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override
		{
			DetailBuilder.EditCategory(TEXT("Mesh")).SetSortOrder(0);
			DetailBuilder.EditCategory(TEXT("Feature")).SetSortOrder(1);
			DetailBuilder.EditCategory(TEXT("Asset")).SetSortOrder(2);
			DetailBuilder.EditCategory(TEXT("Material")).SetSortOrder(3);

			// The details view never offers its reset arrow for a config
			// property, and every parameter here is one. So each row gets the
			// arrow explicitly: shown while the value differs from the class
			// default, and restoring that default when clicked.
			const FResetToDefaultOverride ResetToClassDefault =
				FResetToDefaultOverride::Create(
					FIsResetToDefaultVisible::CreateLambda(
						[](TSharedPtr<IPropertyHandle> PropertyHandle)
						{
							return PropertyHandle->DiffersFromDefault();
						}),
					FResetToDefaultHandler::CreateLambda(
						[](TSharedPtr<IPropertyHandle> PropertyHandle)
						{
							PropertyHandle->ResetToDefault();
						}));
			const TObjectPtr<UClass> SettingsClass = DetailBuilder.GetBaseClass();
			for (TFieldIterator<FProperty> PropertyIt(SettingsClass.Get());
				PropertyIt;
				++PropertyIt)
			{
				if (!PropertyIt->HasAnyPropertyFlags(CPF_Edit))
				{
					continue;
				}
				// The layout builder returns no row for a property this panel
				// does not show.
				if (IDetailPropertyRow* PropertyRow =
						DetailBuilder.EditDefaultProperty(DetailBuilder.GetProperty(
							PropertyIt->GetFName(),
							PropertyIt->GetOwnerClass())))
				{
					PropertyRow->OverrideResetToDefault(ResetToClassDefault);
				}
			}
		}
	};

	TArray<TStrongObjectPtr<UStaticMesh>> GetSelectedStaticMeshes()
	{
		TArray<FAssetData> SelectedAssets;
		AssetSelectionUtils::GetSelectedAssets(SelectedAssets);

		TArray<TStrongObjectPtr<UStaticMesh>> StaticMeshes;
		StaticMeshes.Reserve(SelectedAssets.Num());
		for (const FAssetData& AssetData : SelectedAssets)
		{
			const TStrongObjectPtr<UStaticMesh> StaticMesh(
				Cast<UStaticMesh>(AssetData.GetAsset()));
			if (StaticMesh)
			{
				StaticMeshes.AddUnique(StaticMesh);
			}
		}
		return StaticMeshes;
	}

	bool ClearSourceMeshQueue(UFoliageBakerSourceMeshQueue& MeshQueue)
	{
		if (MeshQueue.StaticMeshes.IsEmpty())
		{
			return false;
		}

		const FScopedTransaction Transaction(LOCTEXT(
			"ClearSourceMeshesTransaction",
			"Clear Foliage Baker Source Meshes"));
		MeshQueue.Modify();
		MeshQueue.StaticMeshes.Reset();
		MeshQueue.PostEditChange();
		return true;
	}

	TArray<TStrongObjectPtr<UStaticMesh>> GetUniqueQueuedStaticMeshes(
		const UFoliageBakerSourceMeshQueue& MeshQueue)
	{
		TArray<TStrongObjectPtr<UStaticMesh>> StaticMeshes;
		StaticMeshes.Reserve(MeshQueue.StaticMeshes.Num());
		for (const TObjectPtr<UStaticMesh>& StaticMesh : MeshQueue.StaticMeshes)
		{
			if (StaticMesh)
			{
				StaticMeshes.AddUnique(TStrongObjectPtr<UStaticMesh>(StaticMesh.Get()));
			}
		}
		return StaticMeshes;
	}

	bool HasAnyQueuedStaticMesh(const UFoliageBakerSourceMeshQueue& MeshQueue)
	{
		return MeshQueue.StaticMeshes.ContainsByPredicate(
			[](const TObjectPtr<UStaticMesh>& StaticMesh)
			{
				return StaticMesh != nullptr;
			});
	}

	FText FormatQueuedStaticMeshCount(const UFoliageBakerSourceMeshQueue& MeshQueue)
	{
		const int32 Count = GetUniqueQueuedStaticMeshes(MeshQueue).Num();
		if (Count == 0)
		{
			return LOCTEXT("QueuedMeshCountEmpty", "None queued");
		}
		return FText::Format(
			LOCTEXT("QueuedMeshCount", "{0} queued"),
			FText::AsNumber(Count));
	}

	struct FPreflightedStaticMesh
	{
		TStrongObjectPtr<UStaticMesh> StaticMesh;
		FFoliageBakerProxyPreflightResult PreflightResult;
	};

	struct FFoliageBakerFeatureControllerState
	{
		FFoliageBakerProxyFeature Feature;
	};
}

struct FFoliageBakerFeatureController::FImpl
{
	TSharedPtr<IDetailsView> DetailsView;
	TSharedPtr<SWidget> Widget;
	TSharedPtr<FFoliageBakerFeatureControllerState> State;
};

TSharedRef<FFoliageBakerFeatureController> FFoliageBakerFeatureController::Create(
	const FFoliageBakerProxyFeature& Feature)
{
	check(Feature.Settings);

	TUniquePtr<FImpl> Impl = MakeUnique<FImpl>();
	Impl->State = MakeShared<FFoliageBakerFeatureControllerState>();
	Impl->State->Feature = Feature;
	FPropertyEditorModule& PropertyEditorModule =
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.bAllowSearch = true;
	DetailsViewArgs.bHideSelectionTip = true;
	DetailsViewArgs.bLockable = false;
	DetailsViewArgs.bShowOptions = Feature.bShowDetailsOptions;
	DetailsViewArgs.bShowPropertyMatrixButton = Feature.bShowPropertyMatrixButton;
	DetailsViewArgs.bUpdatesFromSelection = false;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	Impl->DetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
	Impl->DetailsView->RegisterInstancedCustomPropertyLayout(
		Feature.Settings->GetClass(),
		FOnGetDetailCustomizationInstance::CreateStatic(
			&FFoliageBakerSettingsDetailsCustomization::MakeInstance));
	Impl->DetailsView->SetObject(Feature.Settings.Get());
	// Every edit is written to the settings object's config section, so the
	// panel reopens with the values last used, also in the next editor session.
	Impl->DetailsView->OnFinishedChangingProperties().AddLambda(
		[Settings = Feature.Settings](const FPropertyChangedEvent& PropertyChangedEvent)
		{
			(void)PropertyChangedEvent;
			FFoliageBakerFeatureTool::SaveSettings(*Settings);
		});

	const TWeakPtr<FFoliageBakerFeatureControllerState> WeakState = Impl->State;
	const TWeakPtr<IDetailsView> WeakDetailsView = Impl->DetailsView;

	Impl->Widget = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(12.0f, 0.0f)
		[
			FoliageBakerToolChrome::MakeRecessedPanel(Impl->DetailsView.ToSharedRef())
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(12.0f)
		[
			SNew(SBorder)
			.BorderImage(FoliageBakerToolChrome::HeaderBrush())
			.Padding(FMargin(14.0f, 12.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 16.0f, 0.0f)
				[
					FoliageBakerToolChrome::MakeMuted(
						TAttribute<FText>::CreateLambda([WeakState]()
						{
							const TSharedPtr<FFoliageBakerFeatureControllerState> State =
								WeakState.Pin();
							return State
								? FFoliageBakerFeatureTool::GetBakeBlocker(State->Feature)
								: FText::GetEmpty();
						}))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(SBox)
					.MinDesiredHeight(32.0f)
					[
						SNew(SButton)
						.HAlign(HAlign_Center)
						.VAlign(VAlign_Center)
						.ContentPadding(FMargin(16.0f, 6.0f))
						.Text(LOCTEXT("ResetParametersButton", "Reset Parameters"))
						.ToolTipText(LOCTEXT(
							"ResetParametersTooltip",
							"Restore every parameter of this panel to its default value and save that. The Source Meshes queue and the other panels are not changed. Undo with Ctrl+Z."))
						.OnClicked_Lambda([WeakState, WeakDetailsView]()
						{
							if (const TSharedPtr<FFoliageBakerFeatureControllerState> State =
								WeakState.Pin())
							{
								FFoliageBakerFeatureTool::ResetSettingsToDefaults(
									*State->Feature.Settings);
							}
							if (const TSharedPtr<IDetailsView> DetailsView =
								WeakDetailsView.Pin())
							{
								DetailsView->ForceRefresh();
							}
							return FReply::Handled();
						})
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.MinDesiredWidth(188.0f)
					.MinDesiredHeight(32.0f)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
						.HAlign(HAlign_Center)
						.VAlign(VAlign_Center)
						.ContentPadding(FMargin(16.0f, 6.0f))
						.Text(Feature.BakeButtonText)
						.ToolTipText(Feature.BakeButtonTooltip)
						.IsEnabled_Lambda([WeakState]()
						{
							const TSharedPtr<FFoliageBakerFeatureControllerState> State =
								WeakState.Pin();
							return State
								&& FFoliageBakerFeatureTool::GetBakeBlocker(
									State->Feature).IsEmpty();
						})
						.OnClicked_Lambda([WeakState]()
						{
							if (const TSharedPtr<FFoliageBakerFeatureControllerState> State =
								WeakState.Pin())
							{
								FFoliageBakerFeatureTool::RunProxyBake(
									State->Feature,
									FFoliageBakerBatchOutputChoices(),
									TOptional<EFoliageBakerAssetIssueResponse>());
							}
							return FReply::Handled();
						})
					]
				]
			]
		];

	TSharedRef<FFoliageBakerFeatureController> Controller =
		MakeShareable(new FFoliageBakerFeatureController(MoveTemp(Impl)));
	return Controller;
}

FFoliageBakerFeatureController::FFoliageBakerFeatureController(TUniquePtr<FImpl>&& InImpl)
	: Impl(MoveTemp(InImpl))
{
}

FFoliageBakerFeatureController::~FFoliageBakerFeatureController() = default;

TSharedRef<SWidget> FFoliageBakerFeatureController::GetWidget() const
{
	check(Impl && Impl->Widget.IsValid());
	return Impl->Widget.ToSharedRef();
}

void FFoliageBakerFeatureTool::LoadSettings(UObject& Settings)
{
	// The engine builds a PerObjectConfig object from the values set in code
	// and the object's own config section. It does not copy the config values
	// of the class default object, which is where the project's defaults from
	// the class's config section are. So start from the class defaults and
	// apply the object's saved section over them.
	const TObjectPtr<const UObject> ClassDefaults =
		Settings.GetClass()->GetDefaultObject();
	for (TFieldIterator<FProperty> PropertyIt(Settings.GetClass());
		PropertyIt;
		++PropertyIt)
	{
		if (PropertyIt->HasAnyPropertyFlags(CPF_Config))
		{
			PropertyIt->CopyCompleteValue_InContainer(
				&Settings,
				ClassDefaults.Get());
		}
	}
	Settings.LoadConfig();
}

void FFoliageBakerFeatureTool::SaveSettings(UObject& Settings)
{
	// SaveConfig would by default also copy the saved values into the class
	// default object. That object has to keep the defaults: Reset
	// restores from it and the details view compares against it.
	const bool bAllowCopyToDefaultObject = false;
	Settings.SaveConfig(CPF_Config, nullptr, GConfig, bAllowCopyToDefaultObject);
}

void FFoliageBakerFeatureTool::ResetSettingsToDefaults(
	UObject& Settings,
	const TConstArrayView<FName> KeptPropertyNames)
{
	const FScopedTransaction Transaction(LOCTEXT(
		"ResetSettingsTransaction",
		"Reset Foliage Baker Parameters"));
	Settings.Modify();
	const TObjectPtr<const UObject> ClassDefaults =
		Settings.GetClass()->GetDefaultObject();
	for (TFieldIterator<FProperty> PropertyIt(Settings.GetClass());
		PropertyIt;
		++PropertyIt)
	{
		// Only what the panel shows for editing is a parameter. Properties the
		// tool sets itself, such as a card panel's mode, are not CPF_Edit.
		if (PropertyIt->HasAnyPropertyFlags(CPF_Edit)
			&& !KeptPropertyNames.Contains(PropertyIt->GetFName()))
		{
			PropertyIt->CopyCompleteValue_InContainer(
				&Settings,
				ClassDefaults.Get());
		}
	}
	SaveSettings(Settings);
}

TSharedRef<SWidget> FFoliageBakerFeatureTool::CreateSourceMeshQueuePanel(
	const TStrongObjectPtr<UFoliageBakerSourceMeshQueue>& MeshQueue)
{
	FPropertyEditorModule& PropertyEditorModule =
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	FDetailsViewArgs QueueViewArgs;
	QueueViewArgs.bAllowSearch = false;
	QueueViewArgs.bHideSelectionTip = true;
	QueueViewArgs.bLockable = false;
	QueueViewArgs.bShowOptions = false;
	QueueViewArgs.bShowPropertyMatrixButton = false;
	QueueViewArgs.bUpdatesFromSelection = false;
	QueueViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	const TSharedRef<IDetailsView> QueueView =
		PropertyEditorModule.CreateDetailView(QueueViewArgs);
	QueueView->SetObject(MeshQueue.Get());
	const TWeakPtr<IDetailsView> WeakQueueView = QueueView;

	return FoliageBakerToolChrome::MakeCard(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				FoliageBakerToolChrome::MakeTitle(
					LOCTEXT("SourceMeshesSectionTitle", "Source Meshes"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				FoliageBakerToolChrome::MakeCountBadge(
					TAttribute<FText>::CreateLambda([MeshQueue]()
					{
						return FormatQueuedStaticMeshCount(*MeshQueue);
					}),
					TAttribute<bool>::CreateLambda([MeshQueue]()
					{
						return HasAnyQueuedStaticMesh(*MeshQueue);
					}))
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 6.0f, 0.0f, 8.0f)
		[
			FoliageBakerToolChrome::MakeMuted(LOCTEXT(
				"SourceMeshesSectionHint",
				"Queue one or more Static Mesh assets. Every Proxy Bake feature bakes this queue."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				FoliageBakerToolChrome::MakeIconTextButton(
					FName(TEXT("Icons.Plus")),
					LOCTEXT("AddSelectedMeshes", "Add Selection"),
					LOCTEXT(
						"AddSelectedMeshesTooltip",
						"Add Static Mesh assets selected in the Content Browser without removing meshes already queued."),
					FOnClicked::CreateLambda([MeshQueue, WeakQueueView]()
					{
						if (QueueContentBrowserSelection(*MeshQueue))
						{
							if (const TSharedPtr<IDetailsView> PinnedQueueView =
								WeakQueueView.Pin())
							{
								PinnedQueueView->ForceRefresh();
							}
						}
						return FReply::Handled();
					}))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				FoliageBakerToolChrome::MakeIconTextButton(
					FName(TEXT("Icons.Delete")),
					LOCTEXT("ClearMeshes", "Clear"),
					LOCTEXT(
						"ClearMeshesTooltip",
						"Remove all queued Static Mesh assets."),
					FOnClicked::CreateLambda([MeshQueue, WeakQueueView]()
					{
						if (ClearSourceMeshQueue(*MeshQueue))
						{
							if (const TSharedPtr<IDetailsView> PinnedQueueView =
								WeakQueueView.Pin())
							{
								PinnedQueueView->ForceRefresh();
							}
						}
						return FReply::Handled();
					}),
					TAttribute<bool>::CreateLambda([MeshQueue]()
					{
						return HasAnyQueuedStaticMesh(*MeshQueue);
					}))
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 8.0f, 0.0f, 0.0f)
		[
			SNew(SBox)
			.MaxDesiredHeight(SourceMeshQueueListMaxHeight)
			[
				FoliageBakerToolChrome::MakeRecessedPanel(QueueView)
			]
		],
		FMargin(14.0f, 12.0f));
}

bool FFoliageBakerFeatureTool::QueueContentBrowserSelection(
	UFoliageBakerSourceMeshQueue& MeshQueue)
{
	const TArray<TStrongObjectPtr<UStaticMesh>> SelectedStaticMeshes =
		GetSelectedStaticMeshes();
	const bool bHasNewStaticMesh = SelectedStaticMeshes.ContainsByPredicate(
		[&MeshQueue](const TStrongObjectPtr<UStaticMesh>& StaticMesh)
		{
			return !MeshQueue.StaticMeshes.Contains(StaticMesh.Get());
		});
	if (!bHasNewStaticMesh)
	{
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT(
		"AddSourceMeshesTransaction",
		"Add Foliage Baker Source Meshes"));
	MeshQueue.Modify();
	for (const TStrongObjectPtr<UStaticMesh>& StaticMesh : SelectedStaticMeshes)
	{
		MeshQueue.StaticMeshes.AddUnique(StaticMesh.Get());
	}
	MeshQueue.PostEditChange();
	return true;
}

FText FFoliageBakerFeatureTool::GetBakeBlocker(
	const FFoliageBakerProxyFeature& Feature)
{
	if (!HasAnyQueuedStaticMesh(*Feature.MeshQueue))
	{
		return LOCTEXT(
			"BakeBlockerNoMeshes",
			"Queue at least one Static Mesh.");
	}
	const FText SettingsBlocker = Feature.GetSettingsBlocker();
	if (!SettingsBlocker.IsEmpty())
	{
		return SettingsBlocker;
	}
	if (!HasExistingAsset(Feature.GetMaterialTemplate().ToSoftObjectPath()))
	{
		return LOCTEXT(
			"BakeBlockerNoMaterialTemplate",
			"Select the Parent Material Instance.");
	}
	return FText::GetEmpty();
}

FFoliageBakerProxyBakeBatchResult FFoliageBakerFeatureTool::RunProxyBake(
	const FFoliageBakerProxyFeature& Feature,
	const FFoliageBakerBatchOutputChoices& PresetChoices,
	const TOptional<EFoliageBakerAssetIssueResponse>& AssetIssueResponse)
{
	FFoliageBakerProxyBakeBatchResult BatchResult;
	const FText ResultLogPage = FText::Format(
		LOCTEXT("ResultLogPage", "{0} bake"),
		Feature.DisplayName);
	TArray<TSharedRef<FTokenizedMessage>> ResultMessages;

	BatchResult.Blocker = GetBakeBlocker(Feature);
	TStrongObjectPtr<UMaterialInstanceConstant> MaterialTemplate;
	if (BatchResult.Blocker.IsEmpty())
	{
		MaterialTemplate.Reset(Feature.GetMaterialTemplate().LoadSynchronous());
		if (!MaterialTemplate)
		{
			BatchResult.Blocker = LOCTEXT(
				"MaterialTemplateLoadFailed",
				"The Parent Material Instance could not be loaded.");
		}
	}
	if (!BatchResult.Blocker.IsEmpty())
	{
		ResultMessages.Add(FTokenizedMessage::Create(
			EMessageSeverity::Error,
			BatchResult.Blocker));
		PublishResults(
			ResultLogPage,
			ResultMessages,
			FText::Format(
				LOCTEXT("BakeNotStarted", "{0} bake did not start."),
				Feature.DisplayName));
		return BatchResult;
	}

	const TArray<TStrongObjectPtr<UStaticMesh>> QueuedStaticMeshes =
		GetUniqueQueuedStaticMeshes(*Feature.MeshQueue);

	// The asset pre-check comes first: every queued mesh is checked before any
	// output is settled or baked.
	const FFoliageBakerAssetPrecheckOutcome Precheck =
		FFoliageBakerAssetPrecheck::RunBeforeBake(
			QueuedStaticMeshes,
			AssetIssueResponse);
	if (Precheck.bCancelled)
	{
		// The user closed the pre-check dialog: nothing was changed or baked.
		BatchResult.bCancelled = true;
		return BatchResult;
	}

	TArray<TSharedRef<FTokenizedMessage>> FixMessages;
	for (const FFoliageBakerAssetIssue& FixedIssue : Precheck.FixedIssues)
	{
		FixMessages.Add(MakeMeshResultMessage(
			EMessageSeverity::Info,
			*FixedIssue.StaticMesh,
			FText::Format(
				LOCTEXT(
					"AssetIssueFixed",
					"asset pre-check applied a fix: {0}"),
				FixedIssue.Fix)));
	}
	ResultMessages.Append(FixMessages);

	// A mesh the pre-check left with an issue is not baked.
	TArray<TStrongObjectPtr<UStaticMesh>> StaticMeshes;
	StaticMeshes.Reserve(QueuedStaticMeshes.Num());
	for (const TStrongObjectPtr<UStaticMesh>& QueuedStaticMesh :
		QueuedStaticMeshes)
	{
		const FString IssueDescription =
			FFoliageBakerAssetPrecheck::DescribeIssues(
				Precheck.RemainingIssues,
				*QueuedStaticMesh);
		if (IssueDescription.IsEmpty())
		{
			StaticMeshes.Add(QueuedStaticMesh);
			continue;
		}
		FFoliageBakerProxyBakeMeshResult& MeshResult =
			BatchResult.MeshResults.AddDefaulted_GetRef();
		MeshResult.StaticMesh = QueuedStaticMesh;
		MeshResult.Report = FString::Printf(
			TEXT("failed: asset pre-check: %s"),
			*IssueDescription);
		ResultMessages.Add(MakeMeshResultMessage(
			EMessageSeverity::Error,
			*QueuedStaticMesh,
			FText::FromString(MeshResult.Report)));
	}

	const FFoliageBakerProxyPreflightRequest PreflightRequest =
		Feature.BuildPreflightRequest();

	// Settle every mesh's output before any bake work starts, so the bake
	// itself needs no further answers.
	TArray<FPreflightedStaticMesh> PreflightedStaticMeshes;
	FFoliageBakerBatchOutputChoices BatchChoices = PresetChoices;
	for (int32 MeshIndex = 0; MeshIndex < StaticMeshes.Num(); ++MeshIndex)
	{
		FPreflightedStaticMesh Preflighted;
		Preflighted.StaticMesh = StaticMeshes[MeshIndex];
		FString PreflightError;
		const EFoliageBakerProxyPreflightStatus PreflightStatus =
			FFoliageBakerProxyPreflight::Run(
				*Preflighted.StaticMesh,
				PreflightRequest,
				StaticMeshes.Num() - MeshIndex - 1,
				BatchChoices,
				Preflighted.PreflightResult,
				PreflightError);
		if (PreflightStatus == EFoliageBakerProxyPreflightStatus::Cancelled)
		{
			// The user closed an output dialog: nothing was baked or written.
			// Fixes the asset pre-check already applied stay, so the log
			// still lists them.
			BatchResult.bCancelled = true;
			BatchResult.MeshResults.Reset();
			if (!FixMessages.IsEmpty())
			{
				PublishResults(
					ResultLogPage,
					FixMessages,
					FText::Format(
						LOCTEXT(
							"BakeCancelledAfterFixes",
							"{0} bake cancelled. The asset pre-check fixes stay applied."),
						Feature.DisplayName));
			}
			return BatchResult;
		}
		if (PreflightStatus == EFoliageBakerProxyPreflightStatus::Failed)
		{
			FFoliageBakerProxyBakeMeshResult& MeshResult =
				BatchResult.MeshResults.AddDefaulted_GetRef();
			MeshResult.StaticMesh = Preflighted.StaticMesh;
			MeshResult.Report = FString::Printf(TEXT("failed: %s"), *PreflightError);
			ResultMessages.Add(MakeMeshResultMessage(
				EMessageSeverity::Error,
				*Preflighted.StaticMesh,
				FText::FromString(MeshResult.Report)));
			continue;
		}
		PreflightedStaticMeshes.Add(MoveTemp(Preflighted));
	}

	int32 BakedCount = 0;
	TArray<TStrongObjectPtr<UObject>> CreatedAssets;
	if (!PreflightedStaticMeshes.IsEmpty())
	{
		FScopedSlowTask SlowTask(
			PreflightedStaticMeshes.Num(),
			Feature.BakeSlowTaskText);
		SlowTask.MakeDialog(true);
		for (int32 MeshIndex = 0;
			MeshIndex < PreflightedStaticMeshes.Num();
			++MeshIndex)
		{
			if (SlowTask.ShouldCancel())
			{
				BatchResult.bCancelled = true;
				ResultMessages.Add(FTokenizedMessage::Create(
					EMessageSeverity::Warning,
					FText::Format(
						LOCTEXT(
							"BakeCancelled",
							"Bake cancelled: {0} queued {0}|plural(one=Static Mesh was,other=Static Meshes were) not baked."),
						PreflightedStaticMeshes.Num() - MeshIndex)));
				break;
			}

			const FPreflightedStaticMesh& Preflighted =
				PreflightedStaticMeshes[MeshIndex];
			UStaticMesh& StaticMesh = *Preflighted.StaticMesh;
			SlowTask.EnterProgressFrame(
				1.0f,
				FText::FromString(StaticMesh.GetName()));
			const FFoliageBakerFeatureBakeItemResult ItemResult =
				Feature.BakeStaticMesh(
					StaticMesh,
					*MaterialTemplate,
					Preflighted.PreflightResult);

			FFoliageBakerProxyBakeMeshResult& MeshResult =
				BatchResult.MeshResults.AddDefaulted_GetRef();
			MeshResult.StaticMesh = Preflighted.StaticMesh;
			MeshResult.bSucceeded = ItemResult.bSucceeded;
			MeshResult.Report = ItemResult.Report;
			if (!ItemResult.bSucceeded)
			{
				ResultMessages.Add(MakeMeshResultMessage(
					EMessageSeverity::Error,
					StaticMesh,
					MakeReportDetailText(StaticMesh, ItemResult.Report)));
				continue;
			}

			++BakedCount;
			MeshResult.CreatedAssets = ItemResult.CreatedAssets;
			ResultMessages.Add(MakeMeshResultMessage(
				EMessageSeverity::Info,
				StaticMesh,
				LOCTEXT("MeshBaked", "baked"),
				ItemResult.CreatedAssets));
			CreatedAssets.Append(ItemResult.CreatedAssets);
		}
	}

	SyncCreatedAssetsToContentBrowser(CreatedAssets);
	PublishResults(
		ResultLogPage,
		ResultMessages,
		FText::Format(
			LOCTEXT(
				"BakeSummary",
				"{0}: baked {1} of {2} {2}|plural(one=Static Mesh,other=Static Meshes)."),
			Feature.DisplayName,
			BakedCount,
			QueuedStaticMeshes.Num()));
	return BatchResult;
}

bool FFoliageBakerFeatureTool::HasExistingAsset(const FSoftObjectPath& AssetPath)
{
	if (!AssetPath.IsValid())
	{
		return false;
	}
	if (AssetPath.ResolveObject() != nullptr)
	{
		return true;
	}
	return FPackageName::DoesPackageExist(AssetPath.GetLongPackageName());
}

void FFoliageBakerFeatureTool::SyncCreatedAssetsToContentBrowser(
	const TArray<TStrongObjectPtr<UObject>>& CreatedAssets)
{
	if (!CreatedAssets.IsEmpty() && GEditor)
	{
		// Unreal's Content Browser boundary requires a raw-pointer array.
		TArray<UObject*> BrowserAssets;
		BrowserAssets.Reserve(CreatedAssets.Num());
		for (const TStrongObjectPtr<UObject>& Asset : CreatedAssets)
		{
			if (Asset)
			{
				BrowserAssets.Add(Asset.Get());
			}
		}
		GEditor->SyncBrowserToObjects(BrowserAssets);
	}
}

void FFoliageBakerFeatureTool::RegisterResultLog()
{
	FMessageLogModule& MessageLogModule =
		FModuleManager::LoadModuleChecked<FMessageLogModule>(TEXT("MessageLog"));
	FMessageLogInitializationOptions InitializationOptions;
	InitializationOptions.bShowPages = true;
	MessageLogModule.RegisterLogListing(
		ResultLogName,
		LOCTEXT("ResultLogLabel", "Foliage Baker"),
		InitializationOptions);
}

void FFoliageBakerFeatureTool::UnregisterResultLog()
{
	if (FModuleManager::Get().IsModuleLoaded(TEXT("MessageLog")))
	{
		FModuleManager::GetModuleChecked<FMessageLogModule>(TEXT("MessageLog"))
			.UnregisterLogListing(ResultLogName);
	}
}

TSharedRef<FTokenizedMessage> FFoliageBakerFeatureTool::MakeMeshResultMessage(
	const EMessageSeverity::Type Severity,
	const UStaticMesh& StaticMesh,
	const FText& ResultText,
	const TArray<TStrongObjectPtr<UObject>>& LinkedAssets)
{
	const TSharedRef<FTokenizedMessage> Message =
		FTokenizedMessage::Create(Severity);
	Message->AddToken(FUObjectToken::Create(
		&StaticMesh,
		FText::FromString(StaticMesh.GetName())));
	Message->AddToken(FTextToken::Create(ResultText));
	for (const TStrongObjectPtr<UObject>& LinkedAsset : LinkedAssets)
	{
		if (LinkedAsset)
		{
			Message->AddToken(FUObjectToken::Create(
				LinkedAsset.Get(),
				FText::FromString(LinkedAsset->GetName())));
		}
	}
	return Message;
}

FText FFoliageBakerFeatureTool::MakeReportDetailText(
	const UStaticMesh& StaticMesh,
	const FString& Report)
{
	FString Detail = Report;
	Detail.RemoveFromStart(StaticMesh.GetName());
	Detail.TrimStartAndEndInline();
	return FText::FromString(Detail);
}

void FFoliageBakerFeatureTool::PublishResults(
	const FText& PageLabel,
	const TArray<TSharedRef<FTokenizedMessage>>& ResultMessages,
	const FText& NotificationText)
{
	FMessageLog ResultLog(ResultLogName);
	ResultLog.NewPage(PageLabel);
	ResultLog.AddMessages(ResultMessages);
	ResultLog.Notify(NotificationText, EMessageSeverity::Info, true);
}

#undef LOCTEXT_NAMESPACE
