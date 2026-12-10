#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Misc/Optional.h"
#include "UObject/StrongObjectPtr.h"

class UStaticMesh;

/**
 * One requirement a source Static Mesh does not meet. The asset pre-check runs
 * before every bake, and a mesh with an issue is not baked.
 */
struct FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerAssetIssue
{
	TStrongObjectPtr<UStaticMesh> StaticMesh;
	// Names the requirement, for scripts.
	FName CheckId;
	// What is wrong with the mesh.
	FText Problem;
	// What the one-click fix changes on the mesh.
	FText Fix;
};

/** What a bake does with the issues the asset pre-check finds. */
enum class EFoliageBakerAssetIssueResponse : uint8
{
	// Apply the one-click fix of every issue, then bake.
	Fix,
	// Change no asset. A mesh with an issue is not baked.
	LeaveUnfixed
};

/** What the asset pre-check did before one bake. */
struct FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerAssetPrecheckOutcome
{
	// The user closed the pre-check dialog: no asset was changed and nothing
	// may be baked.
	bool bCancelled = false;
	// Issues the one-click fix removed. Their meshes were changed.
	TArray<FFoliageBakerAssetIssue> FixedIssues;
	// Issues still present. Their meshes must not be baked.
	TArray<FFoliageBakerAssetIssue> RemainingIssues;
};

class FOLIAGEBAKEREDITORCOMMON_API FFoliageBakerAssetPrecheck final
{
public:
	// Every issue of these meshes, in mesh order. Empty when all of them may
	// be baked.
	static TArray<FFoliageBakerAssetIssue> FindIssues(
		TConstArrayView<TStrongObjectPtr<UStaticMesh>> StaticMeshes);

	// Applies the one-click fix of every issue as one undoable edit.
	static void FixIssues(const TArray<FFoliageBakerAssetIssue>& Issues);

	// Runs the pre-check before a bake of these meshes. When it finds issues
	// and Response is unset, it opens the pre-check dialog: Fix All answers
	// Fix, Cancel sets bCancelled.
	static FFoliageBakerAssetPrecheckOutcome RunBeforeBake(
		TConstArrayView<TStrongObjectPtr<UStaticMesh>> StaticMeshes,
		const TOptional<EFoliageBakerAssetIssueResponse>& Response);

	// The Problem texts of the issues this mesh has in Issues, as one line.
	// Empty when it has none.
	static FString DescribeIssues(
		const TArray<FFoliageBakerAssetIssue>& Issues,
		const UStaticMesh& StaticMesh);
};
