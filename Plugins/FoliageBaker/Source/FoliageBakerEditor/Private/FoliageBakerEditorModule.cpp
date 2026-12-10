#include "FoliageBakerEditorModule.h"

#include "FoliageBakerBillboardCloudsModule.h"
#include "FoliageBakerCardsModule.h"
#include "FoliageBakerCardsSettings.h"
#include "FoliageBakerDataBakePanel.h"
#include "FoliageBakerImpostorModule.h"
#include "FoliageBakerFeatureTool.h"
#include "FoliageBakerToolChrome.h"
#include "FoliageBakerScriptLibrary.h"
#include "FoliageBakerTreeHierarchySettings.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateColor.h"
#include "ToolMenus.h"
#include "UObject/ObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FFoliageBakerEditorModule"

namespace
{
	const FName FoliageBakerToolTabName(TEXT("FoliageBakerTools"));
	constexpr int32 DataBakeWorkflowIndex = 0;
	constexpr int32 ProxyBakeWorkflowIndex = 1;

	struct FFoliageBakerFeatureDescriptor
	{
		EFoliageBakerProxyFeatureKind Kind = EFoliageBakerProxyFeatureKind::Billboard;
		FText TabLabel;
		FText Title;
		FText Description;
		FText Metadata;
	};

	const TArray<FFoliageBakerFeatureDescriptor>& GetFeatureDescriptors()
	{
		static const TArray<FFoliageBakerFeatureDescriptor> Descriptors =
		{
			{
				EFoliageBakerProxyFeatureKind::Billboard,
				LOCTEXT("BillboardTab", "Billboard"),
				LOCTEXT("BillboardFeatureTitle", "Billboard"),
				LOCTEXT(
					"BillboardFeatureDescription",
					"Bake one camera-facing plane from a single view, or from two horizontal views 90 degrees apart."),
				LOCTEXT(
					"BillboardFeatureMetadata",
					"Selectable source LOD  |  Single Plane - One View or Single Plane - Two Views  |  orthographic capture")
			},
			{
				EFoliageBakerProxyFeatureKind::CrossCards,
				LOCTEXT("CrossCardsTab", "Cross Cards"),
				LOCTEXT("CrossCardsFeatureTitle", "Cross Cards"),
				LOCTEXT(
					"CrossCardsFeatureDescription",
					"Bake 2-5 equally spaced vertical cards. Every angle is cropped independently and captures both front and back."),
				LOCTEXT(
					"CrossCardsFeatureMetadata",
					"Selectable source LOD  |  2-5 planes  |  front + back")
			},
			{
				EFoliageBakerProxyFeatureKind::Impostor,
				LOCTEXT("ImpostorTab", "Impostor"),
				LOCTEXT("ImpostorFeatureTitle", "Impostor"),
				LOCTEXT(
					"ImpostorFeatureDescription",
					"Bake an octahedrally encoded upper-hemisphere or full-sphere view atlas and a camera-facing cutout proxy."),
				LOCTEXT(
					"ImpostorFeatureMetadata",
					"Selectable source LOD  |  fixed N x N direction grid  |  shared projection and depth range")
			},
			{
				EFoliageBakerProxyFeatureKind::MultiBillboard,
				LOCTEXT("MultiBillboardTab", "MultiBillboard"),
				LOCTEXT("MultiBillboardFeatureTitle", "MultiBillboard"),
				LOCTEXT(
					"MultiBillboardFeatureDescription",
					"Select leaf geometry by material-name keywords, replace each local cluster with camera-facing Billboards, and optionally retain a simplified trunk using the source materials."),
				LOCTEXT(
					"MultiBillboardFeatureMetadata",
					"Selectable source LOD  |  material-based leaf selection  |  optional reduced trunk  |  1-128 local Billboard clusters")
			},
			{
				EFoliageBakerProxyFeatureKind::BillboardClouds,
				LOCTEXT("BillboardCloudsTab", "BillboardClouds"),
				LOCTEXT("BillboardCloudsFeatureTitle", "BillboardClouds"),
				LOCTEXT(
					"BillboardCloudsFeatureDescription",
					"Fit a cloud of planes to the foliage with K-Means clustering and bake every plane into one atlas. Trunk materials can use fixed vertical cross cards instead."),
				LOCTEXT(
					"BillboardCloudsFeatureMetadata",
					"Selectable source LOD  |  1-512 K-Means planes  |  optional trunk cross cards")
			}
		};
		return Descriptors;
	}

	const FFoliageBakerFeatureDescriptor& GetFeatureDescriptor(const int32 Index)
	{
		const TArray<FFoliageBakerFeatureDescriptor>& Descriptors = GetFeatureDescriptors();
		return Descriptors[FMath::Clamp(Index, 0, Descriptors.Num() - 1)];
	}
}

void FFoliageBakerEditorModule::StartupModule()
{
	FEditorDelegates::OnEditorPreExit.AddRaw(
		this,
		&FFoliageBakerEditorModule::HandleEditorPreExit);

	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		FoliageBakerToolTabName,
		FOnSpawnTab::CreateRaw(this, &FFoliageBakerEditorModule::SpawnToolTab))
		.SetDisplayName(LOCTEXT("FoliageBakerToolTabTitle", "Foliage Baker"))
		.SetTooltipText(LOCTEXT("FoliageBakerToolTabTooltip", "Open the foliage Data Bake and Proxy Bake workflows."))
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"))
		.SetMenuType(ETabSpawnerMenuType::Hidden);

	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FFoliageBakerEditorModule::RegisterMenus));
	DataBakeSetMeshCommand = MakeUnique<FAutoConsoleCommand>(
		TEXT("FoliageBaker.DataBake.SetMesh"),
		TEXT("Open the Data Bake tab and assign one Static Mesh object path. Select the Leaf Material, then run Analyze Hierarchy."),
		FConsoleCommandWithArgsDelegate::CreateLambda(
			[this](const TArray<FString>& Arguments)
			{
				if (Arguments.IsEmpty())
				{
					return;
				}
				const TObjectPtr<UStaticMesh> StaticMesh = LoadObject<UStaticMesh>(nullptr, *Arguments[0]);
				if (!StaticMesh)
				{
					return;
				}
				OpenDataBake(
					*StaticMesh,
					GetDataBakeSettings().SourceLODIndex);
			}));
}

void FFoliageBakerEditorModule::ShutdownModule()
{
	FEditorDelegates::OnEditorPreExit.RemoveAll(this);
	DataBakeSetMeshCommand.Reset();

	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);
	if (FSlateApplication::IsInitialized())
	{
		if (TSharedPtr<SDockTab> LiveTab = FGlobalTabmanager::Get()->FindExistingLiveTab(FoliageBakerToolTabName))
		{
			LiveTab->RequestCloseTab();
		}
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(FoliageBakerToolTabName);
	}
	ReleaseToolResources();
}

void FFoliageBakerEditorModule::HandleEditorPreExit()
{
	ReleaseToolResources();
}

void FFoliageBakerEditorModule::ReleaseToolResources()
{
	WorkflowSwitcher.Reset();
	FeatureSwitcher.Reset();
	ProxyFeatureControllers.Reset();
	DataBakePanel.Reset();
	DataBakeSettings.Reset();
	ProxyMeshQueue.Reset();
}

void FFoliageBakerEditorModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);
	const TObjectPtr<UToolMenu> ToolsMenu =
		UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools"));
	if (!ToolsMenu)
	{
		return;
	}

	FToolMenuSection& Section = ToolsMenu->FindOrAddSection(TEXT("FoliageBaker"));
	Section.Label = LOCTEXT("FoliageBakerSection", "Foliage Baker");
	Section.AddMenuEntry(
		TEXT("OpenFoliageBaker"),
		LOCTEXT("OpenFoliageBakerLabel", "Foliage Baker"),
		LOCTEXT("OpenFoliageBakerTooltip", "Open the unified Data Bake and Proxy Bake tool."),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"),
		FToolMenuExecuteAction::CreateRaw(this, &FFoliageBakerEditorModule::ExecuteOpenTool));

	const TObjectPtr<UToolMenu> StaticMeshContextMenu =
		UToolMenus::Get()->ExtendMenu(
			TEXT("ContentBrowser.AssetContextMenu.StaticMesh"));
	if (!StaticMeshContextMenu)
	{
		return;
	}

	StaticMeshContextMenu->FindOrAddSection(TEXT("GetAssetActions")).AddSubMenu(
		TEXT("FoliageBakerProxyBake"),
		LOCTEXT("StaticMeshContextMenuLabel", "Foliage Baker"),
		LOCTEXT(
			"StaticMeshContextMenuTooltip",
			"Queue the selected Static Meshes for a Proxy Bake feature and open its page."),
		FNewToolMenuDelegate::CreateRaw(
			this,
			&FFoliageBakerEditorModule::FillStaticMeshContextMenu),
		false,
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));
}

TSharedRef<SDockTab> FFoliageBakerEditorModule::SpawnToolTab(const FSpawnTabArgs& SpawnTabArgs)
{
	(void)SpawnTabArgs;
	EnsureProxyMeshQueue();
	const TStrongObjectPtr<UFoliageBakerSourceMeshQueue>& MeshQueue =
		ProxyMeshQueue;

	TSharedRef<SSegmentedControl<int32>> WorkflowTabs =
		SNew(SSegmentedControl<int32>)
		.Value_Lambda([this]() { return GetActiveWorkflowIndex(); })
		.OnValueChanged_Lambda(
			[this](const int32 NewWorkflowIndex)
			{
				HandleWorkflowChanged(NewWorkflowIndex);
			})
		.UniformPadding(FMargin(22.0f, 6.0f))
		+ SSegmentedControl<int32>::Slot(DataBakeWorkflowIndex)
		.Text(LOCTEXT("DataBakeWorkflowTab", "Data Bake"))
		.ToolTip(LOCTEXT(
			"DataBakeWorkflowTabTooltip",
			"Analyze one tree, resolve leaf ownership, and bake wind data into UV1, PivPos, and PivAxis."))
		+ SSegmentedControl<int32>::Slot(ProxyBakeWorkflowIndex)
		.Text(LOCTEXT("ProxyBakeWorkflowTab", "Proxy Bake"))
		.ToolTip(LOCTEXT(
			"ProxyBakeWorkflowTabTooltip",
			"Bake Billboard, Cross Cards, Impostor, MultiBillboard, or BillboardClouds proxies from a source LOD."));

	TSharedRef<SSegmentedControl<int32>> FeatureTabs =
		SNew(SSegmentedControl<int32>)
		.Value_Lambda([this]() { return GetActiveFeatureIndex(); })
		.OnValueChanged_Lambda([this](const int32 NewFeatureIndex) { HandleFeatureChanged(NewFeatureIndex); })
		.UniformPadding(FMargin(16.0f, 6.0f))
		.MaxSegmentsPerLine(GetFeatureDescriptors().Num());

	for (int32 FeatureIndex = 0; FeatureIndex < GetFeatureDescriptors().Num(); ++FeatureIndex)
	{
		FeatureTabs->AddSlot(FeatureIndex)
			.HAlign(HAlign_Center)
			.Text(GetFeatureDescriptors()[FeatureIndex].TabLabel);
	}

	SAssignNew(FeatureSwitcher, SWidgetSwitcher);
	ProxyFeatureControllers.Reset();
	for (const FFoliageBakerFeatureDescriptor& Descriptor : GetFeatureDescriptors())
	{
		const TSharedRef<FFoliageBakerFeatureController> Controller =
			FFoliageBakerFeatureController::Create(
				MakeProxyFeature(Descriptor.Kind));
		ProxyFeatureControllers.Add(Controller);
		FeatureSwitcher->AddSlot()
		[
			Controller->GetWidget()
		];
	}

	EnsureDataBakeSettings();
	SAssignNew(DataBakePanel, SFoliageBakerDataBakePanel)
		.Settings(DataBakeSettings);

	TSharedRef<SWidget> ProxyBakePanel =
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(12.0f, 0.0f, 12.0f, 8.0f)
		[
			FFoliageBakerFeatureTool::CreateSourceMeshQueuePanel(MeshQueue)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(12.0f, 0.0f, 12.0f, 8.0f)
		[
			FoliageBakerToolChrome::MakeCard(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					FeatureTabs
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 10.0f, 0.0f, 0.0f)
				[
					FoliageBakerToolChrome::MakeTitle(
						TAttribute<FText>::CreateLambda(
							[this]() { return GetActiveFeatureTitle(); }))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 4.0f, 0.0f, 0.0f)
				[
					FoliageBakerToolChrome::MakeMuted(
						TAttribute<FText>::CreateLambda(
							[this]() { return GetActiveFeatureDescription(); }))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 6.0f, 0.0f, 0.0f)
				[
					FoliageBakerToolChrome::MakeMuted(
						TAttribute<FText>::CreateLambda(
							[this]() { return GetActiveFeatureMetadata(); }))
				],
				FMargin(14.0f, 12.0f))
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(0.0f, 0.0f, 0.0f, 0.0f)
		[
			FeatureSwitcher.ToSharedRef()
		];

	SAssignNew(WorkflowSwitcher, SWidgetSwitcher)
		+ SWidgetSwitcher::Slot()
		[
			DataBakePanel.ToSharedRef()
		]
		+ SWidgetSwitcher::Slot()
		[
			ProxyBakePanel
		];

	TSharedRef<SDockTab> ToolTab = SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(12.0f, 12.0f, 12.0f, 8.0f)
			[
				FoliageBakerToolChrome::MakeCard(
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(SBorder)
							.BorderImage(FoliageBakerToolChrome::RecessedBrush())
							.Padding(FMargin(8.0f))
							[
								SNew(SBox)
								.WidthOverride(24.0f)
								.HeightOverride(24.0f)
								[
									SNew(SImage)
									.Image(FAppStyle::GetBrush("ClassIcon.StaticMesh"))
									.ColorAndOpacity(FSlateColor::UseForeground())
								]
							]
						]
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.Padding(12.0f, 0.0f, 0.0f, 0.0f)
						.VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(STextBlock)
								.Text(LOCTEXT("FoliageBakerHeaderTitle", "Foliage Baker"))
								.TextStyle(FAppStyle::Get(), "LargeText")
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(0.0f, 3.0f, 0.0f, 0.0f)
							[
								FoliageBakerToolChrome::MakeMuted(
									TAttribute<FText>::CreateLambda(
										[this]()
										{
											return GetActiveWorkflowIndex() == DataBakeWorkflowIndex
												? LOCTEXT(
													"FoliageBakerHeaderSubtitleData",
													"Analyze hierarchy, resolve leaf ownership, and bake wind textures.")
												: LOCTEXT(
													"FoliageBakerHeaderSubtitleProxy",
													"Capture a source LOD into a far-field foliage proxy.");
										}),
									false)
							]
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 12.0f, 0.0f, 0.0f)
					[
						WorkflowTabs
					],
					FMargin(14.0f, 12.0f))
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				WorkflowSwitcher.ToSharedRef()
			]
		];

	FeatureSwitcher->SetActiveWidgetIndex(ActiveFeatureIndex);
	WorkflowSwitcher->SetActiveWidgetIndex(ActiveWorkflowIndex);
	return ToolTab;
}

void FFoliageBakerEditorModule::EnsureDataBakeSettings()
{
	FFoliageBakerFeatureTool::EnsureTransientSettings(
		DataBakeSettings,
		FName(TEXT("FoliageBakerTreeHierarchySettings")));
}

UFoliageBakerTreeHierarchySettings& FFoliageBakerEditorModule::GetDataBakeSettings()
{
	EnsureDataBakeSettings();
	return *DataBakeSettings;
}

void FFoliageBakerEditorModule::OpenDataBake(
	UStaticMesh& StaticMesh,
	const int32 SourceLODIndex)
{
	FGlobalTabmanager::Get()->TryInvokeTab(FoliageBakerToolTabName);
	HandleWorkflowChanged(DataBakeWorkflowIndex);
	if (DataBakePanel.IsValid())
	{
		DataBakePanel->SetSource(StaticMesh, SourceLODIndex);
	}
}

TSharedPtr<SFoliageBakerDataBakePanel>
FFoliageBakerEditorModule::GetDataBakePanel() const
{
	return DataBakePanel;
}

void FFoliageBakerEditorModule::EnsureProxyMeshQueue()
{
	FFoliageBakerFeatureTool::EnsureTransientSettings(
		ProxyMeshQueue,
		FName(TEXT("FoliageBakerSourceMeshQueue")));
}

UFoliageBakerSourceMeshQueue& FFoliageBakerEditorModule::GetProxyMeshQueue()
{
	EnsureProxyMeshQueue();
	return *ProxyMeshQueue;
}

FFoliageBakerProxyFeature FFoliageBakerEditorModule::MakeProxyFeature(
	const EFoliageBakerProxyFeatureKind Kind)
{
	EnsureProxyMeshQueue();
	FFoliageBakerCardsModule& CardsModule =
		FModuleManager::LoadModuleChecked<FFoliageBakerCardsModule>(
			TEXT("FoliageBakerCards"));
	switch (Kind)
	{
	case EFoliageBakerProxyFeatureKind::Billboard:
		return CardsModule.MakeFeature(
			EFoliageBakerCardMode::Billboard,
			ProxyMeshQueue);
	case EFoliageBakerProxyFeatureKind::CrossCards:
		return CardsModule.MakeFeature(
			EFoliageBakerCardMode::CrossCards,
			ProxyMeshQueue);
	case EFoliageBakerProxyFeatureKind::Impostor:
		return FModuleManager::LoadModuleChecked<FFoliageBakerImpostorModule>(
			TEXT("FoliageBakerImpostor")).MakeFeature(ProxyMeshQueue);
	case EFoliageBakerProxyFeatureKind::MultiBillboard:
		return CardsModule.MakeFeature(
			EFoliageBakerCardMode::MultiBillboard,
			ProxyMeshQueue);
	case EFoliageBakerProxyFeatureKind::BillboardClouds:
		return FModuleManager::LoadModuleChecked<FFoliageBakerBillboardCloudsModule>(
			TEXT("FoliageBakerBillboardClouds")).MakeFeature(ProxyMeshQueue);
	default:
		checkNoEntry();
		return FFoliageBakerProxyFeature();
	}
}

FText FFoliageBakerEditorModule::GetActiveFeatureTitle() const
{
	return GetFeatureDescriptor(ActiveFeatureIndex).Title;
}

FText FFoliageBakerEditorModule::GetActiveFeatureDescription() const
{
	return GetFeatureDescriptor(ActiveFeatureIndex).Description;
}

FText FFoliageBakerEditorModule::GetActiveFeatureMetadata() const
{
	return GetFeatureDescriptor(ActiveFeatureIndex).Metadata;
}

int32 FFoliageBakerEditorModule::GetActiveFeatureIndex() const
{
	return ActiveFeatureIndex;
}

int32 FFoliageBakerEditorModule::GetActiveWorkflowIndex() const
{
	return ActiveWorkflowIndex;
}

void FFoliageBakerEditorModule::HandleWorkflowChanged(
	const int32 NewWorkflowIndex)
{
	ActiveWorkflowIndex = FMath::Clamp(
		NewWorkflowIndex,
		DataBakeWorkflowIndex,
		ProxyBakeWorkflowIndex);
	if (WorkflowSwitcher.IsValid())
	{
		WorkflowSwitcher->SetActiveWidgetIndex(
			ActiveWorkflowIndex);
	}
}

void FFoliageBakerEditorModule::HandleFeatureChanged(const int32 NewFeatureIndex)
{
	ActiveFeatureIndex = FMath::Clamp(
		NewFeatureIndex,
		0,
		GetFeatureDescriptors().Num() - 1);
	if (FeatureSwitcher.IsValid())
	{
		FeatureSwitcher->SetActiveWidgetIndex(ActiveFeatureIndex);
	}
}

void FFoliageBakerEditorModule::ExecuteOpenTool(const FToolMenuContext& MenuContext)
{
	(void)MenuContext;
	FGlobalTabmanager::Get()->TryInvokeTab(FoliageBakerToolTabName);
}

void FFoliageBakerEditorModule::FillStaticMeshContextMenu(UToolMenu* Menu)
{
	FToolMenuSection& Section = Menu->AddSection(
		TEXT("FoliageBakerProxyBake"),
		LOCTEXT("StaticMeshContextMenuSection", "Queue for Proxy Bake"));
	const TArray<FFoliageBakerFeatureDescriptor>& Descriptors =
		GetFeatureDescriptors();
	for (int32 FeatureIndex = 0; FeatureIndex < Descriptors.Num(); ++FeatureIndex)
	{
		Section.AddMenuEntry(
			FName(TEXT("FoliageBakerFeature"), FeatureIndex),
			Descriptors[FeatureIndex].TabLabel,
			Descriptors[FeatureIndex].Description,
			FSlateIcon(),
			FToolMenuExecuteAction::CreateRaw(
				this,
				&FFoliageBakerEditorModule::ExecuteQueueSelectionForFeature,
				FeatureIndex));
	}
}

void FFoliageBakerEditorModule::ExecuteQueueSelectionForFeature(
	const FToolMenuContext& MenuContext,
	const int32 FeatureIndex)
{
	(void)MenuContext;
	EnsureProxyMeshQueue();
	FFoliageBakerFeatureTool::QueueContentBrowserSelection(*ProxyMeshQueue);
	FGlobalTabmanager::Get()->TryInvokeTab(FoliageBakerToolTabName);
	HandleWorkflowChanged(ProxyBakeWorkflowIndex);
	HandleFeatureChanged(FeatureIndex);
}

IMPLEMENT_MODULE(FFoliageBakerEditorModule, FoliageBakerEditor)

#undef LOCTEXT_NAMESPACE
