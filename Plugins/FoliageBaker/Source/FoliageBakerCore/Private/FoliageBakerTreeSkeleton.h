#pragma once

#include "CoreMinimal.h"

struct FFoliageBakerTreeSkeletonTriangle
{
	FVector A = FVector::ZeroVector;
	FVector B = FVector::ZeroVector;
	FVector C = FVector::ZeroVector;
};

struct FFoliageBakerTreeSkeletonNode
{
	int32 NodeID = INDEX_NONE;
	FVector Position = FVector::ZeroVector;
	double Radius = 1.0;
};

struct FFoliageBakerTreeSkeletonEdge
{
	int32 StartNodeID = INDEX_NONE;
	int32 EndNodeID = INDEX_NONE;
	int32 BranchID = INDEX_NONE;
	int32 ParentBranchID = INDEX_NONE;
	bool bTrunk = false;
	double Radius = 1.0;
	TArray<FVector> Polyline;
};

struct FFoliageBakerTreeSkeletonResult
{
	bool bSucceeded = false;
	int32 RootNodeID = INDEX_NONE;
	// Skeleton voxels connected to the root voxel, the one nearest the pivot.
	// Only these become nodes and edges.
	int32 RootedSkeletonVoxelCount = 0;
	// Skeleton voxels with no path to the root voxel. They are left out of the
	// graph, so the wood around them gets no branch of its own.
	int32 UnrootedSkeletonVoxelCount = 0;
	int32 UncoveredWoodTriangleCount = 0;
	double CellSize = 0.0;
	double MaximumWoodCoverageRatio = 0.0;
	TArray<FFoliageBakerTreeSkeletonNode> Nodes;
	TArray<FFoliageBakerTreeSkeletonEdge> Edges;
	FString Report;
};

class FFoliageBakerTreeSkeleton final
{
public:
	static FFoliageBakerTreeSkeletonResult Build(
		const TArray<FFoliageBakerTreeSkeletonTriangle>& Triangles,
		const FVector& Pivot,
		int32 VoxelResolution = 800,
		bool bGenerateSubbranches = true);
};
