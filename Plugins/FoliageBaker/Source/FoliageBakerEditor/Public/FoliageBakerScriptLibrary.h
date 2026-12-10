#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "FoliageBakerScriptLibrary.generated.h"

class UFoliageBakerProxyBakeSettings;
class UFoliageBakerTreeHierarchySettings;
class UStaticMesh;

/** The Proxy Bake feature pages of the Foliage Baker tool, in tab order. */
UENUM(BlueprintType)
enum class EFoliageBakerProxyFeatureKind : uint8
{
	Billboard,
	CrossCards UMETA(DisplayName = "Cross Cards"),
	Impostor,
	MultiBillboard,
	BillboardClouds
};

/** Where a scripted bake writes the generated proxy mesh: the choices of the Mesh Output dialog. */
UENUM(BlueprintType)
enum class EFoliageBakerScriptMeshOutput : uint8
{
	SeparateMeshAsset UMETA(DisplayName = "Create Separate Mesh Asset"),
	AddToSourceMeshLODs UMETA(DisplayName = "Add To Source Mesh LODs"),
	ReplaceLOD UMETA(DisplayName = "Replace LOD"),
	ReplaceLastLOD UMETA(DisplayName = "Replace Last LOD")
};

/** What a scripted bake does with generated assets that already exist: the choices of the Existing Assets dialog. */
UENUM(BlueprintType)
enum class EFoliageBakerScriptExistingAssets : uint8
{
	UpdateExisting UMETA(DisplayName = "Update Existing"),
	CreateNew UMETA(DisplayName = "Create New")
};

/** The answers a scripted bake gives up front in place of the output dialogs. They apply to every queued mesh. */
USTRUCT(BlueprintType)
struct FFoliageBakerScriptBakeOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Foliage Baker")
	EFoliageBakerScriptMeshOutput MeshOutput = EFoliageBakerScriptMeshOutput::SeparateMeshAsset;

	/** The LOD that Replace LOD replaces. Unused by the other Mesh Output choices. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Foliage Baker")
	int32 ReplaceLODIndex = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Foliage Baker")
	EFoliageBakerScriptExistingAssets ExistingAssets = EFoliageBakerScriptExistingAssets::UpdateExisting;
};

/** What a scripted bake, or one Data Bake step, did with one Static Mesh. */
USTRUCT(BlueprintType)
struct FFoliageBakerScriptMeshResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	TObjectPtr<UStaticMesh> StaticMesh;

	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	bool bSucceeded = false;

	/** The bake report when the bake succeeded, otherwise why it failed. */
	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	FString Report;

	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	TArray<TObjectPtr<UObject>> CreatedAssets;
};

/** One requirement a Static Mesh does not meet in the asset pre-check that runs before every bake. */
USTRUCT(BlueprintType)
struct FFoliageBakerScriptAssetIssue
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	TObjectPtr<UStaticMesh> StaticMesh;

	/** Names the requirement, for example NaniteEnabled. */
	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	FName Check;

	/** What is wrong with the mesh. */
	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	FText Problem;

	/** What the one-click fix changes on the mesh. */
	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	FText Fix;
};

/** One UV0 island of the leaf Material Section selected in Data Bake, with its leaf annotation. */
USTRUCT(BlueprintType)
struct FFoliageBakerScriptLeafIsland
{
	GENERATED_BODY()

	/** The UV0 corners of the island's triangles, three per triangle. */
	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	TArray<FVector2D> TriangleUVs;

	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	bool bHasPivot = false;

	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	FVector2D PivotUV = FVector2D::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	bool bHasTip = false;

	UPROPERTY(BlueprintReadOnly, Category = "Foliage Baker")
	FVector2D TipUV = FVector2D::ZeroVector;
};

/**
 * Script access to the Proxy Bake and Data Bake workflows of the Foliage Baker
 * tool.
 *
 * Every function works on the tool's own state: the settings objects its
 * panels edit, the mesh queue the Proxy Bake pages share, and the Data Bake
 * panel. A bake function runs the code its button runs, so a script sees
 * exactly what the panel would bake.
 */
UCLASS()
class FOLIAGEBAKEREDITOR_API UFoliageBakerScriptLibrary final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** The settings object the panel of this feature edits. A bake reads it as it is. */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker")
	static UFoliageBakerProxyBakeSettings* GetPanelSettings(EFoliageBakerProxyFeatureKind Feature);

	/** The Static Meshes in the Source Meshes queue shared by every feature page. */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker")
	static TArray<UStaticMesh*> GetQueuedStaticMeshes();

	/** Replaces the Source Meshes queue shared by every feature page. */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker")
	static void SetQueuedStaticMeshes(const TArray<UStaticMesh*>& StaticMeshes);

	/** The requirement that keeps this feature's Bake button disabled, or empty text when Bake can run. */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker")
	static FText GetBakeBlocker(EFoliageBakerProxyFeatureKind Feature);

	/**
	 * The issues the asset pre-check finds on these Static Meshes. Every bake
	 * runs this check first and does not bake a mesh that has an issue.
	 */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker")
	static TArray<FFoliageBakerScriptAssetIssue> FindAssetIssues(
		const TArray<UStaticMesh*>& StaticMeshes);

	/**
	 * Applies the one-click fix of every issue these Static Meshes have, as
	 * Fix All in the asset pre-check dialog does. The meshes are changed and
	 * left unsaved. Returns the issues that are still present.
	 */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker")
	static TArray<FFoliageBakerScriptAssetIssue> FixAssetIssues(
		const TArray<UStaticMesh*>& StaticMeshes);

	/**
	 * Runs what this feature's Bake button runs on every queued Static Mesh.
	 * Options answers the output dialogs up front, so none opens. A scripted
	 * bake does not open the asset pre-check dialog and changes no source
	 * mesh: a mesh with an issue gets a failed result that names the issue.
	 * Returns one entry per mesh that reached a result; it is empty when the
	 * bake did not start, and GetBakeBlocker then says why.
	 */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker")
	static TArray<FFoliageBakerScriptMeshResult> BakeProxies(
		EFoliageBakerProxyFeatureKind Feature,
		const FFoliageBakerScriptBakeOptions& Options);

	/**
	 * The settings object the Data Bake panel edits: Pivot Hierarchy and Voxel
	 * Resolution. Change the source mesh and LOD with SetDataBakeSource, which
	 * also reloads the panel.
	 */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker|Data Bake")
	static UFoliageBakerTreeHierarchySettings* GetDataBakeSettings();

	/**
	 * Runs what a Proxy Bake panel's Reset Parameters button runs: every
	 * parameter the panel edits returns to its default value and is saved, as
	 * one undoable step. The mesh queue and the other panels are not changed.
	 */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker")
	static void ResetPanelSettings(EFoliageBakerProxyFeatureKind Feature);

	/**
	 * Saves the current values of a panel settings object (from
	 * GetPanelSettings or GetDataBakeSettings), as an edit in the panel does.
	 * Values a script sets on the object are otherwise not kept.
	 */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker")
	static void SavePanelSettings(UObject* Settings);

	/**
	 * Runs what the Data Bake panel's Reset Parameters button runs: Pivot
	 * Hierarchy and Voxel Resolution return to their default values. The source
	 * mesh, its LOD and the leaf annotations stay. False when the tool has not
	 * been opened.
	 */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker|Data Bake")
	static bool ResetDataBakeSettings();

	/**
	 * Opens the tool on Data Bake and makes this Static Mesh LOD its source,
	 * as picking them in the panel does. False when StaticMesh is null.
	 */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker|Data Bake")
	static bool SetDataBakeSource(UStaticMesh* StaticMesh, int32 SourceLODIndex);

	/**
	 * Selects the leaf Material Section of this material slot, as clicking its
	 * row in the Leaf UV panel does. False when the source mesh has no such
	 * slot or the tool has not been opened.
	 */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker|Data Bake")
	static bool SelectDataBakeLeafMaterial(int32 MaterialIndex);

	/** The UV0 islands of the selected leaf Material Section, in the order the Leaf UV panel lists them. */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker|Data Bake")
	static TArray<FFoliageBakerScriptLeafIsland> GetDataBakeLeafIslands();

	/**
	 * Marks PivotUV and TipUV on one island, as selecting it and clicking both
	 * points on the UV canvas does. False when a point is outside the island;
	 * a point inside it is still stored.
	 */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker|Data Bake")
	static bool SetDataBakeLeafAnnotation(int32 IslandIndex, FVector2D PivotUV, FVector2D TipUV);

	/** Clears PivotUV and TipUV from one island, as selecting it and clicking Clear Points does. */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker|Data Bake")
	static void ClearDataBakeLeafAnnotation(int32 IslandIndex);

	/** Runs what the Analyze Hierarchy button runs. */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker|Data Bake")
	static FFoliageBakerScriptMeshResult AnalyzeDataBakeHierarchy();

	/** Runs what the Resolve Leaves button runs. */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker|Data Bake")
	static FFoliageBakerScriptMeshResult ResolveDataBakeLeaves();

	/**
	 * Runs what the Bake Wind Data button runs. CreatedAssets holds the wind
	 * data textures. It does not open the asset pre-check dialog and does not
	 * change the source mesh: with an issue, the result fails and names it.
	 */
	UFUNCTION(BlueprintCallable, Category = "Foliage Baker|Data Bake")
	static FFoliageBakerScriptMeshResult BakeWindData();
};
