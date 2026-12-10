#pragma once

#include "CoreMinimal.h"
#include "FoliageBakerAssetPrecheck.h"
#include "FoliageBakerProxyBakeSettings.h"
#include "FoliageBakerProxyPreflight.h"
#include "FoliageBakerSourceMeshQueue.h"
#include "Logging/TokenizedMessage.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

class SWidget;
class UMaterialInstanceConstant;
class UObject;
class UStaticMesh;

struct FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerFeatureBakeItemResult
{
	bool bSucceeded = false;
	TArray<TStrongObjectPtr<UObject>> CreatedAssets;
	FString Report;
};

/**
 * One Proxy Bake feature page: the settings it edits, the texts it shows, and
 * how it bakes one Static Mesh. The feature controller owns what every page
 * has in common: saving edited settings, the Bake button and its
 * missing-requirement hint, the batch preflight, and the results notification.
 */
struct FFoliageBakerProxyFeature
{
	// Feature name shown in the results notification and the Message Log page.
	FText DisplayName;
	FText BakeButtonText;
	FText BakeButtonTooltip;
	FText BakeSlowTaskText;
	bool bShowDetailsOptions = true;
	bool bShowPropertyMatrixButton = true;
	TStrongObjectPtr<UFoliageBakerProxyBakeSettings> Settings;
	// The Static Meshes Bake runs on. Every feature page shares one queue.
	TStrongObjectPtr<UFoliageBakerSourceMeshQueue> MeshQueue;
	// Parent Material Instance the current settings bake with.
	TFunction<TSoftObjectPtr<UMaterialInstanceConstant>()> GetMaterialTemplate;
	// The first feature setting that still prevents a bake, or empty text. The
	// controller checks the mesh queue before it and the Parent Material
	// Instance after it.
	TFunction<FText()> GetSettingsBlocker;
	TFunction<FFoliageBakerProxyPreflightRequest()> BuildPreflightRequest;
	TFunction<FFoliageBakerFeatureBakeItemResult(
		UStaticMesh&,
		UMaterialInstanceConstant&,
		const FFoliageBakerProxyPreflightResult&)> BakeStaticMesh;
};

/** What a Proxy Bake batch did with one queued Static Mesh. */
struct FFoliageBakerProxyBakeMeshResult
{
	TStrongObjectPtr<UStaticMesh> StaticMesh;
	bool bSucceeded = false;
	// The bake report when the bake succeeded, otherwise why it failed.
	FString Report;
	TArray<TStrongObjectPtr<UObject>> CreatedAssets;
};

/** The outcome of one Proxy Bake batch. */
struct FFoliageBakerProxyBakeBatchResult
{
	// Set when the batch did not start: the unmet requirement.
	FText Blocker;
	// The user closed the asset pre-check dialog or an output dialog, or
	// cancelled the bake between meshes.
	bool bCancelled = false;
	// One entry per mesh that reached a result, in queue order.
	TArray<FFoliageBakerProxyBakeMeshResult> MeshResults;
};

class FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerFeatureController final
{
public:
	static TSharedRef<FFoliageBakerFeatureController> Create(
		const FFoliageBakerProxyFeature& Feature);

	~FFoliageBakerFeatureController();

	TSharedRef<SWidget> GetWidget() const;

private:
	struct FImpl;

	explicit FFoliageBakerFeatureController(TUniquePtr<FImpl>&& InImpl);

	TUniquePtr<FImpl> Impl;
};

class FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerFeatureTool final
{
public:
	// Creates a panel's settings object on first use and loads its values.
	// ObjectName is part of the object's config section name, so it must stay
	// the same between sessions.
	template <typename StoredSettingsType, typename ConcreteSettingsType = StoredSettingsType>
	static StoredSettingsType& EnsureTransientSettings(
		TStrongObjectPtr<StoredSettingsType>& Settings,
		const FName ObjectName)
	{
		if (!Settings.IsValid())
		{
			Settings.Reset(NewObject<ConcreteSettingsType>(
				GetTransientPackage(),
				ObjectName,
				RF_Transactional));
			LoadSettings(*Settings);
		}
		return *Settings;
	}

	// Gives a panel settings object the class defaults and then the values
	// saved in its own config section. The class defaults are the values set
	// in code plus the project's defaults from the class's config section.
	static void LoadSettings(UObject& Settings);

	template <typename BakeResultType>
	static FFoliageBakerFeatureBakeItemResult MakeBakeItemResult(
		const BakeResultType& Result)
	{
		FFoliageBakerFeatureBakeItemResult ItemResult;
		ItemResult.bSucceeded = Result.bSucceeded;
		ItemResult.CreatedAssets = Result.CreatedAssets;
		ItemResult.Report = Result.Report;
		return ItemResult;
	}

	// Writes a panel settings object's values to its config section. The
	// class default object is left alone, so it keeps the defaults.
	static void SaveSettings(UObject& Settings);

	// Restores every parameter the panel lets the user edit to its class
	// default and saves the result, as one undoable step. Properties named in
	// KeptPropertyNames are the panel's inputs and stay as they are.
	static void ResetSettingsToDefaults(
		UObject& Settings,
		TConstArrayView<FName> KeptPropertyNames = TConstArrayView<FName>());

	// The shared Source Meshes card: the queued count, Add Selection, Clear,
	// and the editable queue itself.
	static TSharedRef<SWidget> CreateSourceMeshQueuePanel(
		const TStrongObjectPtr<UFoliageBakerSourceMeshQueue>& MeshQueue);

	// Queues the Static Meshes selected in the Content Browser that are not
	// queued yet. Returns whether any mesh was added.
	static bool QueueContentBrowserSelection(UFoliageBakerSourceMeshQueue& MeshQueue);

	static bool HasExistingAsset(const FSoftObjectPath& AssetPath);

	// The first requirement that still prevents this feature's bake, in the
	// panel's top-to-bottom order, or empty text when Bake can run.
	static FText GetBakeBlocker(const FFoliageBakerProxyFeature& Feature);

	// Bakes every queued Static Mesh of the feature. This is what the Bake
	// button runs. The asset pre-check runs first: AssetIssueResponse answers
	// its dialog up front, and a mesh left with an issue is not baked.
	// PresetChoices answers the output dialogs up front; a dialog opens only
	// for an answer that is left unset.
	static FFoliageBakerProxyBakeBatchResult RunProxyBake(
		const FFoliageBakerProxyFeature& Feature,
		const FFoliageBakerBatchOutputChoices& PresetChoices,
		const TOptional<EFoliageBakerAssetIssueResponse>& AssetIssueResponse);

	static void SyncCreatedAssetsToContentBrowser(
		const TArray<TStrongObjectPtr<UObject>>& CreatedAssets);

	// The Message Log listing that receives one page per bake or analysis.
	static void RegisterResultLog();
	static void UnregisterResultLog();

	// One result row: links the mesh, states what happened to it, then links
	// the assets that came out of it.
	static TSharedRef<FTokenizedMessage> MakeMeshResultMessage(
		EMessageSeverity::Type Severity,
		const UStaticMesh& StaticMesh,
		const FText& ResultText,
		const TArray<TStrongObjectPtr<UObject>>& LinkedAssets =
			TArray<TStrongObjectPtr<UObject>>());

	// Bake reports open with the mesh name on its own line. A result row
	// already links the mesh, so this returns only what follows the name.
	static FText MakeReportDetailText(
		const UStaticMesh& StaticMesh,
		const FString& Report);

	// Adds one Message Log page holding these rows and raises the notification
	// that links to it.
	static void PublishResults(
		const FText& PageLabel,
		const TArray<TSharedRef<FTokenizedMessage>>& ResultMessages,
		const FText& NotificationText);
};
