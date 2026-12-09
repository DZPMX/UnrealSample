#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"

class SDockTab;
class SWidget;
class SWidgetSwitcher;
class SFoliageBakerDataBakePanel;
class FSpawnTabArgs;
class FAutoConsoleCommand;
class FFoliageBakerFeatureController;
class UFoliageBakerSourceMeshQueue;
class UFoliageBakerTreeHierarchySettings;
class UStaticMesh;
class UToolMenu;
struct FFoliageBakerProxyFeature;
struct FToolMenuContext;
enum class EFoliageBakerProxyFeatureKind : uint8;

class FFoliageBakerEditorModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	// One Proxy Bake feature as its panel and the script library use it: the
	// settings object the panel edits, the shared mesh queue, and its bake.
	FFoliageBakerProxyFeature MakeProxyFeature(EFoliageBakerProxyFeatureKind Kind);
	// The Static Mesh queue shared by every Proxy Bake feature page.
	UFoliageBakerSourceMeshQueue& GetProxyMeshQueue();

	// The settings object the Data Bake panel edits.
	UFoliageBakerTreeHierarchySettings& GetDataBakeSettings();
	// Opens the tool on Data Bake and makes this Static Mesh LOD its source,
	// as picking them on the page does.
	void OpenDataBake(UStaticMesh& StaticMesh, int32 SourceLODIndex);
	// The Data Bake page. Null until the tool tab has been opened once.
	TSharedPtr<SFoliageBakerDataBakePanel> GetDataBakePanel() const;

private:
	void HandleEditorPreExit();
	void ReleaseToolResources();
	void RegisterMenus();
	void ExecuteOpenTool(const FToolMenuContext& MenuContext);
	// Fills the Content Browser Static Mesh context submenu: one entry per
	// Proxy Bake feature.
	void FillStaticMeshContextMenu(UToolMenu* Menu);
	// Queues the Content Browser selection and opens the feature's page.
	void ExecuteQueueSelectionForFeature(
		const FToolMenuContext& MenuContext,
		int32 FeatureIndex);
	TSharedRef<SDockTab> SpawnToolTab(const FSpawnTabArgs& SpawnTabArgs);
	void EnsureDataBakeSettings();
	void EnsureProxyMeshQueue();
	FText GetActiveFeatureTitle() const;
	FText GetActiveFeatureDescription() const;
	FText GetActiveFeatureMetadata() const;
	int32 GetActiveWorkflowIndex() const;
	int32 GetActiveFeatureIndex() const;
	void HandleWorkflowChanged(int32 NewWorkflowIndex);
	void HandleFeatureChanged(int32 NewFeatureIndex);

	int32 ActiveWorkflowIndex = 0;
	int32 ActiveFeatureIndex = 0;
	TStrongObjectPtr<UFoliageBakerTreeHierarchySettings> DataBakeSettings;
	// The Static Mesh queue shared by every Proxy Bake feature page.
	TStrongObjectPtr<UFoliageBakerSourceMeshQueue> ProxyMeshQueue;
	TSharedPtr<SFoliageBakerDataBakePanel> DataBakePanel;
	TSharedPtr<SWidgetSwitcher> WorkflowSwitcher;
	TSharedPtr<SWidgetSwitcher> FeatureSwitcher;
	TArray<TSharedPtr<FFoliageBakerFeatureController>> ProxyFeatureControllers;
	TUniquePtr<FAutoConsoleCommand> DataBakeSetMeshCommand;
};
