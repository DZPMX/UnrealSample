#include "FoliageBakerTreeSkeleton.h"
#include "FoliageBakerTreeSkeletonGpu.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "Implicit/Solidify.h"
#include "Spatial/FastWinding.h"
#include "Spatial/MeshAABBTree3.h"

namespace
{
	using UE::Geometry::FDynamicMesh3;
	using UE::Geometry::FAxisAlignedBox3d;
	using UE::Geometry::FVector3i;
	using UE::Geometry::TMeshAABBTree3;
	using UE::Geometry::TFastWindingTree;
	using UE::Geometry::TImplicitSolidify;

	constexpr double CoverageRadiusScale = 1.6;
	constexpr double MinimumExtractedPathCellCount = 4.0;
	constexpr double MinimumExtractedPathRadiusScale = 5.0;
	constexpr double CenterlineSimplificationCellScale = 0.35;
	constexpr double SkeletonRootBandBaseDiameterScale = 2.0;
	constexpr double SkeletonMinimumRootBandLengthFraction = 0.02;
	constexpr double SkeletonMaximumRootBandLengthFraction = 0.08;
	constexpr double SkeletonRootMaximumRisePersistenceFraction = 0.25;

	struct FQueueEntry
	{
		int32 Index = INDEX_NONE;
		double Distance = TNumericLimits<double>::Max();
	};

	struct FQueueEntryLess
	{
		bool operator()(const FQueueEntry& First, const FQueueEntry& Second) const
		{
			return First.Distance == Second.Distance
				? First.Index < Second.Index
				: First.Distance < Second.Distance;
		}
	};

	int32 GridIndex(const FVector3i& Coordinate, const FVector3i& Dimensions)
	{
		return Coordinate.X
			+ Dimensions.X * (Coordinate.Y + Dimensions.Y * Coordinate.Z);
	}

	FVector3i GridCoordinate(const int32 Index, const FVector3i& Dimensions)
	{
		const int32 PlaneSize = Dimensions.X * Dimensions.Y;
		const int32 Z = Index / PlaneSize;
		const int32 Remainder = Index - Z * PlaneSize;
		const int32 Y = Remainder / Dimensions.X;
		return FVector3i(Remainder - Y * Dimensions.X, Y, Z);
	}

	bool IsInsideGrid(const FVector3i& Coordinate, const FVector3i& Dimensions)
	{
		return Coordinate.X >= 0 && Coordinate.Y >= 0 && Coordinate.Z >= 0
			&& Coordinate.X < Dimensions.X
			&& Coordinate.Y < Dimensions.Y
			&& Coordinate.Z < Dimensions.Z;
	}

	FVector GridPosition(
		const int32 Index,
		const FVector3i& Dimensions,
		const FVector3f& Origin,
		const double CellSize)
	{
		const FVector3i Coordinate = GridCoordinate(Index, Dimensions);
		return FVector(Origin)
			+ FVector(Coordinate) * CellSize;
	}

	double PointSegmentDistanceSquared(
		const FVector& Point,
		const FVector& Start,
		const FVector& End)
	{
		return FVector::DistSquared(
			Point,
			FMath::ClosestPointOnSegment(Point, Start, End));
	}

	void SimplifyPolylineRecursive(
		const TArray<FVector>& Points,
		const int32 FirstIndex,
		const int32 LastIndex,
		const double ToleranceSquared,
		TBitArray<>& KeepPoints)
	{
		if (LastIndex <= FirstIndex + 1)
		{
			return;
		}

		double MaximumDistanceSquared = 0.0;
		int32 MaximumIndex = INDEX_NONE;
		for (int32 PointIndex = FirstIndex + 1; PointIndex < LastIndex; ++PointIndex)
		{
			const double DistanceSquared = PointSegmentDistanceSquared(
				Points[PointIndex],
				Points[FirstIndex],
				Points[LastIndex]);
			if (DistanceSquared > MaximumDistanceSquared)
			{
				MaximumDistanceSquared = DistanceSquared;
				MaximumIndex = PointIndex;
			}
		}
		if (MaximumIndex == INDEX_NONE || MaximumDistanceSquared <= ToleranceSquared)
		{
			return;
		}

		KeepPoints[MaximumIndex] = true;
		SimplifyPolylineRecursive(
			Points,
			FirstIndex,
			MaximumIndex,
			ToleranceSquared,
			KeepPoints);
		SimplifyPolylineRecursive(
			Points,
			MaximumIndex,
			LastIndex,
			ToleranceSquared,
			KeepPoints);
	}

	void SmoothAndSimplifyPolyline(
		TArray<FVector>& Polyline,
		const double CellSize)
	{
		if (Polyline.Num() <= 2)
		{
			return;
		}

		for (int32 PassIndex = 0; PassIndex < 2; ++PassIndex)
		{
			TArray<FVector> Smoothed = Polyline;
			for (int32 PointIndex = 1; PointIndex + 1 < Polyline.Num(); ++PointIndex)
			{
				Smoothed[PointIndex] = (
					Polyline[PointIndex - 1]
					+ Polyline[PointIndex] * 2.0
					+ Polyline[PointIndex + 1]) / 4.0;
			}
			Polyline = MoveTemp(Smoothed);
		}

		TBitArray<> KeepPoints(false, Polyline.Num());
		KeepPoints[0] = true;
		KeepPoints[Polyline.Num() - 1] = true;
		SimplifyPolylineRecursive(
			Polyline,
			0,
			Polyline.Num() - 1,
			FMath::Square(CellSize * CenterlineSimplificationCellScale),
			KeepPoints);
		TArray<FVector> Simplified;
		for (int32 PointIndex = 0; PointIndex < Polyline.Num(); ++PointIndex)
		{
			if (KeepPoints[PointIndex])
			{
				Simplified.Add(Polyline[PointIndex]);
			}
		}
		Polyline = MoveTemp(Simplified);
	}

	double PolylineLength(const TArray<FVector>& Polyline)
	{
		double Length = 0.0;
		for (int32 PointIndex = 1; PointIndex < Polyline.Num(); ++PointIndex)
		{
			Length += FVector::Distance(
				Polyline[PointIndex - 1],
				Polyline[PointIndex]);
		}
		return Length;
	}

	struct FSkeletonEdgeLocation
	{
		int32 EdgeIndex = INDEX_NONE;
		double DistanceSquared = TNumericLimits<double>::Max();
	};

	FSkeletonEdgeLocation FindClosestSkeletonEdgeLocation(
		const FVector& Position,
		const TArray<FFoliageBakerTreeSkeletonEdge>& Edges)
	{
		FSkeletonEdgeLocation Result;
		for (int32 EdgeIndex = 0; EdgeIndex < Edges.Num(); ++EdgeIndex)
		{
			const FFoliageBakerTreeSkeletonEdge& Edge = Edges[EdgeIndex];
			for (int32 SegmentIndex = 0;
				SegmentIndex + 1 < Edge.Polyline.Num();
				++SegmentIndex)
			{
				const FVector Candidate = FMath::ClosestPointOnSegment(
					Position,
					Edge.Polyline[SegmentIndex],
					Edge.Polyline[SegmentIndex + 1]);
				const double DistanceSquared = FVector::DistSquared(
					Position,
					Candidate);
				if (DistanceSquared < Result.DistanceSquared)
				{
					Result.EdgeIndex = EdgeIndex;
					Result.DistanceSquared = DistanceSquared;
				}
			}
		}
		return Result;
	}

	double MeasureDominantPathScore(
		const int32 NodeID,
		const TArray<TArray<int32>>& OutgoingEdges,
		const TArray<FFoliageBakerTreeSkeletonEdge>& Edges,
		TArray<double>& Scores)
	{
		if (Scores.IsValidIndex(NodeID) && Scores[NodeID] >= 0.0)
		{
			return Scores[NodeID];
		}
		double Score = 0.0;
		if (OutgoingEdges.IsValidIndex(NodeID))
		{
			for (const int32 EdgeIndex : OutgoingEdges[NodeID])
			{
				if (!Edges.IsValidIndex(EdgeIndex))
				{
					continue;
				}
				const FFoliageBakerTreeSkeletonEdge& Edge = Edges[EdgeIndex];
				const double CandidateScore = PolylineLength(Edge.Polyline)
					* FMath::Square(FMath::Max(Edge.Radius, 1.0))
					+ MeasureDominantPathScore(
						Edge.EndNodeID,
						OutgoingEdges,
						Edges,
						Scores);
				Score = FMath::Max(Score, CandidateScore);
			}
		}
		if (Scores.IsValidIndex(NodeID))
		{
			Scores[NodeID] = Score;
		}
		return Score;
	}

	double MeasureSubtreeMaximumProjection(
		const int32 NodeID,
		const FVector& Pivot,
		const FVector& TrunkAxis,
		const TArray<TArray<int32>>& OutgoingEdges,
		const TArray<FFoliageBakerTreeSkeletonNode>& Nodes,
		const TArray<FFoliageBakerTreeSkeletonEdge>& Edges)
	{
		double MaximumProjection = Nodes.IsValidIndex(NodeID)
			? FVector::DotProduct(Nodes[NodeID].Position - Pivot, TrunkAxis)
			: 0.0;
		if (!OutgoingEdges.IsValidIndex(NodeID))
		{
			return MaximumProjection;
		}
		for (const int32 EdgeIndex : OutgoingEdges[NodeID])
		{
			if (!Edges.IsValidIndex(EdgeIndex))
			{
				continue;
			}
			MaximumProjection = FMath::Max(
				MaximumProjection,
				MeasureSubtreeMaximumProjection(
					Edges[EdgeIndex].EndNodeID,
					Pivot,
					TrunkAxis,
					OutgoingEdges,
					Nodes,
					Edges));
		}
		return MaximumProjection;
	}

	double MeasureSubtreePersistenceLength(
		const int32 NodeID,
		const TArray<TArray<int32>>& OutgoingEdges,
		const TArray<FFoliageBakerTreeSkeletonEdge>& Edges)
	{
		double MaximumLength = 0.0;
		if (!OutgoingEdges.IsValidIndex(NodeID))
		{
			return MaximumLength;
		}
		for (const int32 EdgeIndex : OutgoingEdges[NodeID])
		{
			if (!Edges.IsValidIndex(EdgeIndex))
			{
				continue;
			}
			const FFoliageBakerTreeSkeletonEdge& Edge = Edges[EdgeIndex];
			MaximumLength = FMath::Max(
				MaximumLength,
				PolylineLength(Edge.Polyline)
					+ MeasureSubtreePersistenceLength(
						Edge.EndNodeID,
						OutgoingEdges,
						Edges));
		}
		return MaximumLength;
	}

	void MarkRootSubtreeAsTrunk(
		const int32 EdgeIndex,
		const TArray<TArray<int32>>& OutgoingEdges,
		TArray<FFoliageBakerTreeSkeletonEdge>& Edges)
	{
		if (!Edges.IsValidIndex(EdgeIndex) || Edges[EdgeIndex].bTrunk)
		{
			return;
		}
		FFoliageBakerTreeSkeletonEdge& Edge = Edges[EdgeIndex];
		Edge.bTrunk = true;
		Edge.BranchID = INDEX_NONE;
		Edge.ParentBranchID = INDEX_NONE;
		if (!OutgoingEdges.IsValidIndex(Edge.EndNodeID))
		{
			return;
		}
		for (const int32 ChildEdgeIndex : OutgoingEdges[Edge.EndNodeID])
		{
			MarkRootSubtreeAsTrunk(ChildEdgeIndex, OutgoingEdges, Edges);
		}
	}

	void AssignBranchSubtree(
		const int32 EdgeIndex,
		const int32 BranchID,
		const int32 ParentBranchID,
		const TArray<TArray<int32>>& OutgoingEdges,
		TArray<FFoliageBakerTreeSkeletonEdge>& Edges)
	{
		if (!Edges.IsValidIndex(EdgeIndex)
			|| Edges[EdgeIndex].bTrunk)
		{
			return;
		}
		FFoliageBakerTreeSkeletonEdge& Edge = Edges[EdgeIndex];
		Edge.BranchID = BranchID;
		Edge.ParentBranchID = ParentBranchID;
		if (!OutgoingEdges.IsValidIndex(Edge.EndNodeID))
		{
			return;
		}
		const TArray<int32>& ChildEdges = OutgoingEdges[Edge.EndNodeID];
		for (const int32 ChildEdgeIndex : ChildEdges)
		{
			if (!Edges.IsValidIndex(ChildEdgeIndex)
				|| Edges[ChildEdgeIndex].bTrunk)
			{
				continue;
			}
			AssignBranchSubtree(
				ChildEdgeIndex,
				BranchID,
				ParentBranchID,
				OutgoingEdges,
				Edges);
		}
	}

	void AssignPrimaryBranch(
		const int32 StartEdgeIndex,
		const TArray<TArray<int32>>& OutgoingEdges,
		const TArray<double>& SubtreeScores,
		TArray<FFoliageBakerTreeSkeletonEdge>& Edges,
		int32& NextBranchID)
	{
		const int32 PrimaryBranchID = NextBranchID++;
		int32 EdgeIndex = StartEdgeIndex;
		while (Edges.IsValidIndex(EdgeIndex) && !Edges[EdgeIndex].bTrunk)
		{
			FFoliageBakerTreeSkeletonEdge& Edge = Edges[EdgeIndex];
			Edge.BranchID = PrimaryBranchID;
			Edge.ParentBranchID = INDEX_NONE;
			if (!OutgoingEdges.IsValidIndex(Edge.EndNodeID))
			{
				break;
			}
			const TArray<int32>& ChildEdges = OutgoingEdges[Edge.EndNodeID];
			int32 ContinuationEdgeIndex = INDEX_NONE;
			double BestScore = -1.0;
			for (const int32 ChildEdgeIndex : ChildEdges)
			{
				if (!Edges.IsValidIndex(ChildEdgeIndex) || Edges[ChildEdgeIndex].bTrunk)
				{
					continue;
				}
				const FFoliageBakerTreeSkeletonEdge& ChildEdge = Edges[ChildEdgeIndex];
				const double Score = PolylineLength(ChildEdge.Polyline)
					* FMath::Square(FMath::Max(ChildEdge.Radius, 1.0))
					+ (SubtreeScores.IsValidIndex(ChildEdge.EndNodeID)
						? SubtreeScores[ChildEdge.EndNodeID]
						: 0.0);
				if (Score > BestScore)
				{
					BestScore = Score;
					ContinuationEdgeIndex = ChildEdgeIndex;
				}
			}
			for (const int32 ChildEdgeIndex : ChildEdges)
			{
				if (!Edges.IsValidIndex(ChildEdgeIndex)
					|| Edges[ChildEdgeIndex].bTrunk
					|| ChildEdgeIndex == ContinuationEdgeIndex)
				{
					continue;
				}
				// Deeper forks stay in this subbranch so leaves remain at level four.
				AssignBranchSubtree(
					ChildEdgeIndex,
					NextBranchID++,
					PrimaryBranchID,
					OutgoingEdges,
					Edges);
			}
			EdgeIndex = ContinuationEdgeIndex;
		}
	}

	double MeasureSourceRadius(
		const FVector& Position,
		const TMeshAABBTree3<FDynamicMesh3>& SourceSpatial,
		const double CellSize)
	{
		double DistanceSquared = TNumericLimits<double>::Max();
		const int32 TriangleID = SourceSpatial.FindNearestTriangle(
			FVector3d(Position),
			DistanceSquared);
		return TriangleID == INDEX_NONE || !FMath::IsFinite(DistanceSquared)
			? CellSize
			: FMath::Max(CellSize, FMath::Sqrt(FMath::Max(0.0, DistanceSquared)));
	}

	int32 ApplyTreeSemantics(
		const FVector& Pivot,
		FFoliageBakerTreeSkeletonResult& Result,
		const bool bGenerateSubbranches)
	{
		TArray<TArray<int32>> OutgoingEdges;
		OutgoingEdges.SetNum(Result.Nodes.Num());
		for (int32 EdgeIndex = 0; EdgeIndex < Result.Edges.Num(); ++EdgeIndex)
		{
			const FFoliageBakerTreeSkeletonEdge& Edge = Result.Edges[EdgeIndex];
			if (OutgoingEdges.IsValidIndex(Edge.StartNodeID))
			{
				OutgoingEdges[Edge.StartNodeID].Add(EdgeIndex);
			}
		}
		TArray<double> SubtreeScores;
		SubtreeScores.Init(-1.0, Result.Nodes.Num());
		MeasureDominantPathScore(
			Result.RootNodeID,
			OutgoingEdges,
			Result.Edges,
			SubtreeScores);
		int32 TrunkNodeID = Result.RootNodeID;
		while (OutgoingEdges.IsValidIndex(TrunkNodeID)
			&& !OutgoingEdges[TrunkNodeID].IsEmpty())
		{
			int32 BestEdgeIndex = INDEX_NONE;
			double BestScore = -1.0;
			for (const int32 EdgeIndex : OutgoingEdges[TrunkNodeID])
			{
				const FFoliageBakerTreeSkeletonEdge& Edge = Result.Edges[EdgeIndex];
				const double Score = PolylineLength(Edge.Polyline)
					* FMath::Square(FMath::Max(Edge.Radius, 1.0))
					+ (SubtreeScores.IsValidIndex(Edge.EndNodeID)
						? SubtreeScores[Edge.EndNodeID]
						: 0.0);
				if (Score > BestScore)
				{
					BestScore = Score;
					BestEdgeIndex = EdgeIndex;
				}
			}
			if (!Result.Edges.IsValidIndex(BestEdgeIndex))
			{
				break;
			}
			Result.Edges[BestEdgeIndex].bTrunk = true;
			Result.Edges[BestEdgeIndex].BranchID = INDEX_NONE;
			Result.Edges[BestEdgeIndex].ParentBranchID = INDEX_NONE;
			TrunkNodeID = Result.Edges[BestEdgeIndex].EndNodeID;
		}

		const FVector TrunkAxis = Result.Nodes.IsValidIndex(TrunkNodeID)
			? (Result.Nodes[TrunkNodeID].Position - Pivot).GetSafeNormal()
			: FVector::UpVector;
		TArray<int32> TrunkNodeIDs;
		TArray<double> TrunkNodeDistances;
		int32 CurrentTrunkNodeID = Result.RootNodeID;
		double TrunkLength = 0.0;
		double FirstTrunkEdgeRadius = 0.0;
		while (Result.Nodes.IsValidIndex(CurrentTrunkNodeID))
		{
			TrunkNodeIDs.Add(CurrentTrunkNodeID);
			TrunkNodeDistances.Add(TrunkLength);
			int32 NextTrunkEdgeIndex = INDEX_NONE;
			if (OutgoingEdges.IsValidIndex(CurrentTrunkNodeID))
			{
				for (const int32 EdgeIndex : OutgoingEdges[CurrentTrunkNodeID])
				{
					if (Result.Edges.IsValidIndex(EdgeIndex)
						&& Result.Edges[EdgeIndex].bTrunk)
					{
						NextTrunkEdgeIndex = EdgeIndex;
						break;
					}
				}
			}
			if (!Result.Edges.IsValidIndex(NextTrunkEdgeIndex))
			{
				break;
			}
			if (FirstTrunkEdgeRadius <= 0.0)
			{
				FirstTrunkEdgeRadius = Result.Edges[NextTrunkEdgeIndex].Radius;
			}
			TrunkLength += PolylineLength(
				Result.Edges[NextTrunkEdgeIndex].Polyline);
			CurrentTrunkNodeID = Result.Edges[NextTrunkEdgeIndex].EndNodeID;
		}
		const double RootNodeRadius = Result.Nodes.IsValidIndex(Result.RootNodeID)
			? Result.Nodes[Result.RootNodeID].Radius
			: 0.0;
		const double BaseTrunkDiameter = FMath::Max(
			RootNodeRadius,
			FirstTrunkEdgeRadius) * 2.0;
		const double RootBandLength = FMath::Clamp(
			BaseTrunkDiameter * SkeletonRootBandBaseDiameterScale,
			TrunkLength * SkeletonMinimumRootBandLengthFraction,
			TrunkLength * SkeletonMaximumRootBandLengthFraction);
		for (int32 TrunkNodeIndex = 0;
			TrunkNodeIndex < TrunkNodeIDs.Num();
			++TrunkNodeIndex)
		{
			if (!TrunkNodeDistances.IsValidIndex(TrunkNodeIndex)
				|| TrunkNodeDistances[TrunkNodeIndex] > RootBandLength)
			{
				continue;
			}
			const int32 CandidateNodeID = TrunkNodeIDs[TrunkNodeIndex];
			if (!OutgoingEdges.IsValidIndex(CandidateNodeID))
			{
				continue;
			}
			for (const int32 EdgeIndex : OutgoingEdges[CandidateNodeID])
			{
				if (!Result.Edges.IsValidIndex(EdgeIndex)
					|| Result.Edges[EdgeIndex].bTrunk)
				{
					continue;
				}
				const FFoliageBakerTreeSkeletonEdge& CandidateEdge =
					Result.Edges[EdgeIndex];
				const double SubtreeMaximumProjection =
					MeasureSubtreeMaximumProjection(
						CandidateEdge.EndNodeID,
						Pivot,
						TrunkAxis,
						OutgoingEdges,
						Result.Nodes,
						Result.Edges);
				const double PersistenceLength = PolylineLength(
					CandidateEdge.Polyline)
					+ MeasureSubtreePersistenceLength(
						CandidateEdge.EndNodeID,
						OutgoingEdges,
						Result.Edges);
				const double InitialRise = CandidateEdge.Polyline.Num() >= 2
					? FVector::DotProduct(
						CandidateEdge.Polyline.Last()
							- CandidateEdge.Polyline[0],
						TrunkAxis)
					: 0.0;
				const double MaximumInitialRise = FMath::Max(
					PersistenceLength * SkeletonRootMaximumRisePersistenceFraction,
					CandidateEdge.Radius * 2.0);
				if (SubtreeMaximumProjection <= RootBandLength
					&& InitialRise <= MaximumInitialRise)
				{
					MarkRootSubtreeAsTrunk(
						EdgeIndex,
						OutgoingEdges,
						Result.Edges);
				}
			}
		}

		int32 NextBranchID = 0;
		for (const FFoliageBakerTreeSkeletonEdge& TrunkEdge : Result.Edges)
		{
			if (!TrunkEdge.bTrunk
				|| !OutgoingEdges.IsValidIndex(TrunkEdge.EndNodeID))
			{
				continue;
			}
			for (const int32 EdgeIndex : OutgoingEdges[TrunkEdge.EndNodeID])
			{
				if (Result.Edges[EdgeIndex].bTrunk
					|| Result.Edges[EdgeIndex].BranchID != INDEX_NONE)
				{
					continue;
				}
				if (bGenerateSubbranches)
				{
					AssignPrimaryBranch(
						EdgeIndex,
						OutgoingEdges,
						SubtreeScores,
						Result.Edges,
						NextBranchID);
				}
				else
				{
					AssignBranchSubtree(
						EdgeIndex,
						NextBranchID++,
						INDEX_NONE,
						OutgoingEdges,
						Result.Edges);
				}
			}
		}
		if (OutgoingEdges.IsValidIndex(Result.RootNodeID))
		{
			for (const int32 EdgeIndex : OutgoingEdges[Result.RootNodeID])
			{
				if (Result.Edges[EdgeIndex].bTrunk
					|| Result.Edges[EdgeIndex].BranchID != INDEX_NONE)
				{
					continue;
				}
				if (bGenerateSubbranches)
				{
					AssignPrimaryBranch(
						EdgeIndex,
						OutgoingEdges,
						SubtreeScores,
						Result.Edges,
						NextBranchID);
				}
				else
				{
					AssignBranchSubtree(
						EdgeIndex,
						NextBranchID++,
						INDEX_NONE,
						OutgoingEdges,
						Result.Edges);
				}
			}
		}

		return NextBranchID;
	}

	bool BuildSparseGpuSkeletonGraph(
		const FFoliageBakerGpuTreeSkeletonResult& GpuResult,
		const FVector& Pivot,
		const TMeshAABBTree3<FDynamicMesh3>& SourceSpatial,
		FFoliageBakerTreeSkeletonResult& Result)
	{
		if (!GpuResult.bSucceeded || GpuResult.SkeletonVoxelIndices.IsEmpty())
		{
			return false;
		}
		TArray<int32> VoxelIndices = GpuResult.SkeletonVoxelIndices;
		const TArray<float>& VoxelRadii = GpuResult.SkeletonVoxelRadii;
		TMap<int32, double> RadiusByVoxelIndex;
		RadiusByVoxelIndex.Reserve(VoxelIndices.Num());
		for (int32 SparseIndex = 0;
			SparseIndex < VoxelIndices.Num();
			++SparseIndex)
		{
			if (VoxelRadii.IsValidIndex(SparseIndex))
			{
				RadiusByVoxelIndex.Add(
					VoxelIndices[SparseIndex],
					static_cast<double>(VoxelRadii[SparseIndex]));
			}
		}
		VoxelIndices.Sort();
		const FVector3i Dimensions(
			GpuResult.Dimensions.X,
			GpuResult.Dimensions.Y,
			GpuResult.Dimensions.Z);
		const FVector3f GridOrigin(GpuResult.GridOrigin);
		TMap<int32, int32> SparseIndexByVoxel;
		SparseIndexByVoxel.Reserve(VoxelIndices.Num());
		for (int32 SparseIndex = 0;
			SparseIndex < VoxelIndices.Num();
			++SparseIndex)
		{
			SparseIndexByVoxel.Add(
				VoxelIndices[SparseIndex],
				SparseIndex);
		}

		int32 RootSparseIndex = INDEX_NONE;
		double RootDistanceSquared = TNumericLimits<double>::Max();
		for (int32 SparseIndex = 0;
			SparseIndex < VoxelIndices.Num();
			++SparseIndex)
		{
			const double DistanceSquared = FVector::DistSquared(
				GridPosition(
					VoxelIndices[SparseIndex],
					Dimensions,
					GridOrigin,
					GpuResult.CellSize),
				Pivot);
			if (DistanceSquared < RootDistanceSquared)
			{
				RootDistanceSquared = DistanceSquared;
				RootSparseIndex = SparseIndex;
			}
		}
		if (RootSparseIndex == INDEX_NONE)
		{
			return false;
		}

		TArray<double> RadiusBySparseIndex;
		RadiusBySparseIndex.Init(-1.0, VoxelIndices.Num());
		for (int32 SparseIndex = 0;
			SparseIndex < VoxelIndices.Num();
			++SparseIndex)
		{
			const int32 VoxelIndex = VoxelIndices[SparseIndex];
			RadiusBySparseIndex[SparseIndex] = RadiusByVoxelIndex.Contains(VoxelIndex)
				? FMath::Max(
					GpuResult.CellSize,
					RadiusByVoxelIndex.FindRef(VoxelIndex))
				: MeasureSourceRadius(
					GridPosition(
						VoxelIndex,
						Dimensions,
						GridOrigin,
						GpuResult.CellSize),
					SourceSpatial,
					GpuResult.CellSize);
		}
		TArray<double> Distances;
		Distances.Init(TNumericLimits<double>::Max(), VoxelIndices.Num());
		TArray<int32> Predecessors;
		Predecessors.Init(INDEX_NONE, VoxelIndices.Num());
		TArray<FQueueEntry> Queue;
		const FQueueEntryLess QueueEntryLess;
		Distances[RootSparseIndex] = 0.0;
		Queue.HeapPush(FQueueEntry{RootSparseIndex, 0.0}, QueueEntryLess);
		while (!Queue.IsEmpty())
		{
			FQueueEntry Entry;
			Queue.HeapPop(Entry, QueueEntryLess, EAllowShrinking::No);
			if (Entry.Distance > Distances[Entry.Index])
			{
				continue;
			}
			const int32 VoxelIndex = VoxelIndices[Entry.Index];
			const FVector3i Coordinate = GridCoordinate(VoxelIndex, Dimensions);
			for (int32 OffsetZ = -1; OffsetZ <= 1; ++OffsetZ)
			{
				for (int32 OffsetY = -1; OffsetY <= 1; ++OffsetY)
				{
					for (int32 OffsetX = -1; OffsetX <= 1; ++OffsetX)
					{
						if (OffsetX == 0 && OffsetY == 0 && OffsetZ == 0)
						{
							continue;
						}
						const FVector3i NeighborCoordinate = Coordinate
							+ FVector3i(OffsetX, OffsetY, OffsetZ);
						if (!IsInsideGrid(NeighborCoordinate, Dimensions))
						{
							continue;
						}
						const int32 NeighborVoxelIndex = GridIndex(
							NeighborCoordinate,
							Dimensions);
						if (!SparseIndexByVoxel.Contains(NeighborVoxelIndex))
						{
							continue;
						}
						const int32 NeighborSparseIndex = SparseIndexByVoxel.FindRef(
							NeighborVoxelIndex);
						const double StepLength = GpuResult.CellSize * FMath::Sqrt(
							static_cast<double>(OffsetX * OffsetX + OffsetY * OffsetY + OffsetZ * OffsetZ));
						const double ClearanceInCells = FMath::Max(
							1.0,
							RadiusBySparseIndex[NeighborSparseIndex] / GpuResult.CellSize);
						const double CenterlineCostScale = 1.0
							+ 16.0 / FMath::Square(ClearanceInCells);
						const double CandidateDistance = Entry.Distance
							+ StepLength * CenterlineCostScale;
						const bool bShorter = CandidateDistance
							< Distances[NeighborSparseIndex] - UE_DOUBLE_SMALL_NUMBER;
						const bool bStableTie = FMath::IsNearlyEqual(
							CandidateDistance,
							Distances[NeighborSparseIndex],
							UE_DOUBLE_SMALL_NUMBER)
							&& (Predecessors[NeighborSparseIndex] == INDEX_NONE
								|| Entry.Index < Predecessors[NeighborSparseIndex]);
						if (bShorter || bStableTie)
						{
							Distances[NeighborSparseIndex] = CandidateDistance;
							Predecessors[NeighborSparseIndex] = Entry.Index;
							Queue.HeapPush(
								FQueueEntry{NeighborSparseIndex, CandidateDistance},
								QueueEntryLess);
						}
					}
				}
			}
		}

		int32 ReachableVoxelCount = 0;
		for (int32 SparseIndex = 0; SparseIndex < Distances.Num(); ++SparseIndex)
		{
			if (Distances[SparseIndex] == TNumericLimits<double>::Max())
			{
				continue;
			}
			++ReachableVoxelCount;
		}

		TBitArray<> Active(false, VoxelIndices.Num());
		TBitArray<> Covered(false, VoxelIndices.Num());
		Active[RootSparseIndex] = true;
		TArray<int32> CandidateOrder;
		CandidateOrder.Reserve(ReachableVoxelCount);
		for (int32 SparseIndex = 0; SparseIndex < Distances.Num(); ++SparseIndex)
		{
			if (Distances[SparseIndex] != TNumericLimits<double>::Max())
			{
				CandidateOrder.Add(SparseIndex);
			}
		}
		CandidateOrder.Sort(
			[&Distances, &VoxelIndices](const int32 FirstIndex, const int32 SecondIndex)
			{
				return Distances[FirstIndex] == Distances[SecondIndex]
					? VoxelIndices[FirstIndex] > VoxelIndices[SecondIndex]
					: Distances[FirstIndex] > Distances[SecondIndex];
			});

		const auto MarkPathCoverage = [
			&Covered,
			&Dimensions,
			&GpuResult,
			&RadiusBySparseIndex,
			&SparseIndexByVoxel,
			&VoxelIndices](const TArray<int32>& PathSparseIndices)
			{
				for (const int32 PathSparseIndex : PathSparseIndices)
				{
					const FVector3i PathCoordinate = GridCoordinate(
						VoxelIndices[PathSparseIndex],
						Dimensions);
					const double CoverageRadius = RadiusBySparseIndex[PathSparseIndex]
						* CoverageRadiusScale
						+ GpuResult.CellSize * 0.75;
					const int32 CellRadius = FMath::CeilToInt(
						CoverageRadius / GpuResult.CellSize);
					const double CoverageRadiusSquared = FMath::Square(CoverageRadius);
					for (int32 OffsetZ = -CellRadius; OffsetZ <= CellRadius; ++OffsetZ)
					{
						for (int32 OffsetY = -CellRadius; OffsetY <= CellRadius; ++OffsetY)
						{
							for (int32 OffsetX = -CellRadius; OffsetX <= CellRadius; ++OffsetX)
							{
								const double OffsetDistanceSquared = FMath::Square(GpuResult.CellSize)
									* static_cast<double>(
										OffsetX * OffsetX
										+ OffsetY * OffsetY
										+ OffsetZ * OffsetZ);
								if (OffsetDistanceSquared > CoverageRadiusSquared)
								{
									continue;
								}
								const FVector3i CoveredCoordinate = PathCoordinate
									+ FVector3i(OffsetX, OffsetY, OffsetZ);
								if (!IsInsideGrid(CoveredCoordinate, Dimensions))
								{
									continue;
								}
								const int32 CoveredVoxelIndex = GridIndex(
									CoveredCoordinate,
									Dimensions);
								if (SparseIndexByVoxel.Contains(CoveredVoxelIndex))
								{
									Covered[SparseIndexByVoxel.FindRef(CoveredVoxelIndex)] = true;
								}
							}
						}
					}
				}
			};

		TArray<int32> RootPath;
		RootPath.Add(RootSparseIndex);
		MarkPathCoverage(RootPath);
		for (;;)
		{
			int32 TipSparseIndex = INDEX_NONE;
			for (const int32 CandidateSparseIndex : CandidateOrder)
			{
				if (!Covered[CandidateSparseIndex])
				{
					TipSparseIndex = CandidateSparseIndex;
					break;
				}
			}
			if (TipSparseIndex == INDEX_NONE)
			{
				break;
			}

			TArray<int32> ExtractedPath;
			TArray<double> ExtractedRadii;
			double ExtractedLength = 0.0;
			int32 CurrentSparseIndex = TipSparseIndex;
			while (CurrentSparseIndex != INDEX_NONE
				&& !Active[CurrentSparseIndex])
			{
				ExtractedPath.Add(CurrentSparseIndex);
				ExtractedRadii.Add(RadiusBySparseIndex[CurrentSparseIndex]);
				const int32 ParentSparseIndex = Predecessors[CurrentSparseIndex];
				if (!VoxelIndices.IsValidIndex(ParentSparseIndex))
				{
					break;
				}
				ExtractedLength += FVector::Distance(
					GridPosition(
						VoxelIndices[CurrentSparseIndex],
						Dimensions,
						GridOrigin,
						GpuResult.CellSize),
					GridPosition(
						VoxelIndices[ParentSparseIndex],
						Dimensions,
						GridOrigin,
						GpuResult.CellSize));
				CurrentSparseIndex = ParentSparseIndex;
			}
			if (Active.IsValidIndex(CurrentSparseIndex))
			{
				ExtractedPath.Add(CurrentSparseIndex);
			}
			MarkPathCoverage(ExtractedPath);
			if (ExtractedRadii.IsEmpty())
			{
				continue;
			}
			ExtractedRadii.Sort();
			const double MedianRadius = ExtractedRadii[
				ExtractedRadii.Num() / 2];
			const double MinimumPathLength = FMath::Max(
				GpuResult.CellSize * MinimumExtractedPathCellCount,
				MedianRadius * MinimumExtractedPathRadiusScale);
			if (ExtractedLength < MinimumPathLength)
			{
				continue;
			}
			for (const int32 PathSparseIndex : ExtractedPath)
			{
				Active[PathSparseIndex] = true;
			}
		}

		for (;;)
		{
			TArray<int32> PruneChildCounts;
			PruneChildCounts.Init(0, VoxelIndices.Num());
			for (int32 SparseIndex = 0;
				SparseIndex < Predecessors.Num();
				++SparseIndex)
			{
				if (Active[SparseIndex]
					&& Active.IsValidIndex(Predecessors[SparseIndex])
					&& Active[Predecessors[SparseIndex]])
				{
					++PruneChildCounts[Predecessors[SparseIndex]];
				}
			}

			bool bRemovedPath = false;
			for (int32 TipSparseIndex = 0;
				TipSparseIndex < VoxelIndices.Num();
				++TipSparseIndex)
			{
				if (!Active[TipSparseIndex]
					|| TipSparseIndex == RootSparseIndex
					|| PruneChildCounts[TipSparseIndex] != 0)
				{
					continue;
				}

				TArray<int32> TerminalPath;
				TArray<double> TerminalRadii;
				double TerminalLength = 0.0;
				int32 CurrentSparseIndex = TipSparseIndex;
				while (CurrentSparseIndex != INDEX_NONE
					&& CurrentSparseIndex != RootSparseIndex)
				{
					TerminalPath.Add(CurrentSparseIndex);
					TerminalRadii.Add(
						RadiusBySparseIndex[CurrentSparseIndex]);
					const int32 ParentSparseIndex =
						Predecessors[CurrentSparseIndex];
					if (!VoxelIndices.IsValidIndex(ParentSparseIndex))
					{
						break;
					}
					TerminalLength += FVector::Distance(
						GridPosition(
							VoxelIndices[CurrentSparseIndex],
							Dimensions,
							GridOrigin,
							GpuResult.CellSize),
						GridPosition(
							VoxelIndices[ParentSparseIndex],
							Dimensions,
							GridOrigin,
							GpuResult.CellSize));
					if (ParentSparseIndex == RootSparseIndex
						|| PruneChildCounts[ParentSparseIndex] > 1)
					{
						break;
					}
					CurrentSparseIndex = ParentSparseIndex;
				}
				if (TerminalRadii.IsEmpty())
				{
					continue;
				}

				TerminalRadii.Sort();
				const double MedianRadius = TerminalRadii[
					TerminalRadii.Num() / 2];
				const double MinimumLength = FMath::Max(
					GpuResult.CellSize * MinimumExtractedPathCellCount,
					MedianRadius * MinimumExtractedPathRadiusScale);
				if (TerminalLength >= MinimumLength)
				{
					continue;
				}
				for (const int32 PathSparseIndex : TerminalPath)
				{
					Active[PathSparseIndex] = false;
				}
				bRemovedPath = true;
			}
			if (!bRemovedPath)
			{
				break;
			}
		}

		TArray<TArray<int32>> Children;
		Children.SetNum(VoxelIndices.Num());
		for (int32 SparseIndex = 0; SparseIndex < Predecessors.Num(); ++SparseIndex)
		{
			if (Active[SparseIndex]
				&& Active.IsValidIndex(Predecessors[SparseIndex])
				&& Active[Predecessors[SparseIndex]])
			{
				Children[Predecessors[SparseIndex]].Add(SparseIndex);
			}
		}
		TArray<int32> NodeIDBySparseIndex;
		NodeIDBySparseIndex.Init(INDEX_NONE, VoxelIndices.Num());
		for (int32 SparseIndex = 0; SparseIndex < Distances.Num(); ++SparseIndex)
		{
			if (!Active[SparseIndex]
				|| (SparseIndex != RootSparseIndex && Children[SparseIndex].Num() == 1))
			{
				continue;
			}
			FFoliageBakerTreeSkeletonNode& Node = Result.Nodes.AddDefaulted_GetRef();
			Node.NodeID = Result.Nodes.Num() - 1;
			Node.Position = SparseIndex == RootSparseIndex
				? Pivot
				: GridPosition(
					VoxelIndices[SparseIndex],
					Dimensions,
					GridOrigin,
					GpuResult.CellSize);
			Node.Radius = RadiusBySparseIndex[SparseIndex];
			Node.Kind = SparseIndex == RootSparseIndex
				? EFoliageBakerTreeSkeletonNodeKind::Root
				: Children[SparseIndex].Num() > 1
					? EFoliageBakerTreeSkeletonNodeKind::Fork
					: EFoliageBakerTreeSkeletonNodeKind::Tip;
			NodeIDBySparseIndex[SparseIndex] = Node.NodeID;
		}
		Result.RootNodeID = NodeIDBySparseIndex[RootSparseIndex];

		for (int32 StartSparseIndex = 0;
			StartSparseIndex < NodeIDBySparseIndex.Num();
			++StartSparseIndex)
		{
			const int32 StartNodeID = NodeIDBySparseIndex[StartSparseIndex];
			if (StartNodeID == INDEX_NONE)
			{
				continue;
			}
			for (const int32 FirstChildSparseIndex : Children[StartSparseIndex])
			{
				TArray<int32> EdgeSparseIndices;
				EdgeSparseIndices.Add(StartSparseIndex);
				int32 CurrentSparseIndex = FirstChildSparseIndex;
				while (CurrentSparseIndex != INDEX_NONE)
				{
					EdgeSparseIndices.Add(CurrentSparseIndex);
					if (NodeIDBySparseIndex[CurrentSparseIndex] != INDEX_NONE)
					{
						break;
					}
					CurrentSparseIndex = Children[CurrentSparseIndex].Num() == 1
						? Children[CurrentSparseIndex][0]
						: INDEX_NONE;
				}
				if (CurrentSparseIndex == INDEX_NONE
					|| NodeIDBySparseIndex[CurrentSparseIndex] == INDEX_NONE)
				{
					continue;
				}
				FFoliageBakerTreeSkeletonEdge& Edge = Result.Edges.AddDefaulted_GetRef();
				Edge.EdgeID = Result.Edges.Num() - 1;
				Edge.StartNodeID = StartNodeID;
				Edge.EndNodeID = NodeIDBySparseIndex[CurrentSparseIndex];
				TArray<double> Radii;
				for (const int32 EdgeSparseIndex : EdgeSparseIndices)
				{
					const FVector Position = EdgeSparseIndex == RootSparseIndex
						? Pivot
						: GridPosition(
							VoxelIndices[EdgeSparseIndex],
							Dimensions,
							GridOrigin,
							GpuResult.CellSize);
					Edge.Polyline.Add(Position);
					Radii.Add(RadiusBySparseIndex[EdgeSparseIndex]);
				}
				SmoothAndSimplifyPolyline(Edge.Polyline, GpuResult.CellSize);
				Radii.Sort();
				Edge.Radius = Radii.IsEmpty()
					? GpuResult.CellSize
					: Radii[Radii.Num() / 2];
				Result.Nodes[Edge.EndNodeID].ParentNodeID = StartNodeID;
			}
		}

		Result.OccupiedVoxelCount = GpuResult.OccupiedVoxelCount;
		Result.OccupiedComponentCount = 1;
		Result.ConnectedComponentCount = 1;
		Result.RootedSkeletonVoxelCount = ReachableVoxelCount;
		Result.UnrootedSkeletonVoxelCount =
			VoxelIndices.Num() - ReachableVoxelCount;
		Result.CellSize = GpuResult.CellSize;
		return !Result.Nodes.IsEmpty() && !Result.Edges.IsEmpty();
	}
}

FFoliageBakerTreeSkeletonResult FFoliageBakerTreeSkeleton::Build(
	const TArray<FFoliageBakerTreeSkeletonTriangle>& Triangles,
	const FVector& Pivot,
	const int32 VoxelResolution,
	const bool bGenerateSubbranches)
{
	FFoliageBakerTreeSkeletonResult Result;
	if (Triangles.IsEmpty())
	{
		Result.Report = TEXT("No wood triangles were supplied to the skeleton builder.");
		return Result;
	}

	FDynamicMesh3 SourceMesh;
	for (const FFoliageBakerTreeSkeletonTriangle& Triangle : Triangles)
	{
		if (Triangle.A.ContainsNaN()
			|| Triangle.B.ContainsNaN()
			|| Triangle.C.ContainsNaN())
		{
			continue;
		}
		const int32 A = SourceMesh.AppendVertex(FVector3d(Triangle.A));
		const int32 B = SourceMesh.AppendVertex(FVector3d(Triangle.B));
		const int32 C = SourceMesh.AppendVertex(FVector3d(Triangle.C));
		SourceMesh.AppendTriangle(A, B, C);
	}
	if (SourceMesh.TriangleCount() == 0)
	{
		Result.Report = TEXT("Wood triangles contain no finite geometry.");
		return Result;
	}

	const FAxisAlignedBox3d SourceBounds = SourceMesh.GetBounds();
	const double CellSize = SourceBounds.MaxDim() / VoxelResolution;
	if (!FMath::IsFinite(CellSize) || CellSize <= UE_DOUBLE_SMALL_NUMBER)
	{
		Result.Report = TEXT("Wood bounds cannot define a finite voxel size.");
		return Result;
	}
	Result.CellSize = CellSize;

	TMeshAABBTree3<FDynamicMesh3> SourceSpatial(&SourceMesh);
	TFastWindingTree<FDynamicMesh3> SourceWinding(&SourceSpatial);
	TImplicitSolidify<FDynamicMesh3> Solidify(
		&SourceMesh,
		&SourceSpatial,
		&SourceWinding);
	Solidify.ExtendBounds = CellSize * 2.0;
	Solidify.MeshCellSize = CellSize;
	Solidify.WindingThreshold = 0.5;
	Solidify.SurfaceSearchSteps = 3;
	Solidify.bSolidAtBoundaries = true;
	const FDynamicMesh3 SolidMesh(&Solidify.Generate());
	if (SolidMesh.TriangleCount() == 0)
	{
		Result.Report = TEXT("Voxel solidification produced no wood volume.");
		return Result;
	}

	TArray<FFoliageBakerTreeSkeletonTriangle> SolidTriangles;
	SolidTriangles.Reserve(SolidMesh.TriangleCount());
	for (const int32 TriangleID : SolidMesh.TriangleIndicesItr())
	{
		const UE::Geometry::FIndex3i Triangle = SolidMesh.GetTriangle(TriangleID);
		FFoliageBakerTreeSkeletonTriangle& SolidTriangle =
			SolidTriangles.AddDefaulted_GetRef();
		SolidTriangle.A = FVector(SolidMesh.GetVertex(Triangle.A));
		SolidTriangle.B = FVector(SolidMesh.GetVertex(Triangle.B));
		SolidTriangle.C = FVector(SolidMesh.GetVertex(Triangle.C));
	}

	const FFoliageBakerGpuTreeSkeletonResult GpuSkeleton =
		FFoliageBakerTreeSkeletonGpu::Build(
			SolidTriangles,
			FBox(FVector(SourceBounds.Min), FVector(SourceBounds.Max)),
			Pivot,
			VoxelResolution);
	if (GpuSkeleton.bSucceeded
		&& BuildSparseGpuSkeletonGraph(
			GpuSkeleton,
			Pivot,
			SourceSpatial,
			Result))
	{
		for (const FFoliageBakerTreeSkeletonTriangle& Triangle : Triangles)
		{
			if (Triangle.A.ContainsNaN()
				|| Triangle.B.ContainsNaN()
				|| Triangle.C.ContainsNaN())
			{
				continue;
			}
			const TStaticArray<FVector, 4> Samples{
				Triangle.A,
				Triangle.B,
				Triangle.C,
				(Triangle.A + Triangle.B + Triangle.C) / 3.0};
			double TriangleMaximumRatio = 0.0;
			for (const FVector& Sample : Samples)
			{
				const FSkeletonEdgeLocation Location =
					FindClosestSkeletonEdgeLocation(Sample, Result.Edges);
				if (!Result.Edges.IsValidIndex(Location.EdgeIndex))
				{
					continue;
				}
				const double CoverageRadius = FMath::Max(
					Result.Edges[Location.EdgeIndex].Radius + Result.CellSize * 0.75,
					Result.CellSize);
				TriangleMaximumRatio = FMath::Max(
					TriangleMaximumRatio,
					FMath::Sqrt(Location.DistanceSquared) / CoverageRadius);
			}
			Result.MaximumWoodCoverageRatio = FMath::Max(
				Result.MaximumWoodCoverageRatio,
				TriangleMaximumRatio);
			if (TriangleMaximumRatio > 1.75)
			{
				++Result.UncoveredWoodTriangleCount;
			}
		}

		const int32 BranchCount = ApplyTreeSemantics(
			Pivot,
			Result,
			bGenerateSubbranches);
		Result.bSucceeded = !Result.Nodes.IsEmpty() && !Result.Edges.IsEmpty();
		Result.Report = FString::Printf(
			TEXT("%s %d node(s), %d edge(s), %d branch group(s), %d skeleton voxel(s) not connected to the root, %d uncovered wood triangle(s), %.2f maximum wood coverage ratio."),
			*GpuSkeleton.Report,
			Result.Nodes.Num(),
			Result.Edges.Num(),
			BranchCount,
			Result.UnrootedSkeletonVoxelCount,
			Result.UncoveredWoodTriangleCount,
			Result.MaximumWoodCoverageRatio);
		return Result;
	}

	Result.Report = FString::Printf(
		TEXT("GPU tree skeletonization did not produce a rooted skeleton graph: %s"),
		*GpuSkeleton.Report);
	return Result;
}
