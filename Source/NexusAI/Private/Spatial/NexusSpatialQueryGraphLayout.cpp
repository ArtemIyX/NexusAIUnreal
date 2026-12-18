#include "Spatial/NexusSpatialQueryGraphCompiler.h"

#if WITH_EDITOR
namespace Nexus::Spatial
{
namespace
{
using ENode = ENexusSpatialGraphNodeKind;
using EPin = ENexusSpatialGraphPin;

constexpr int32 ColumnSpacing = 400;
constexpr int32 RowSpacing = 260;
constexpr int32 UnconnectedColumns = 4;

struct FPredicateChild
{
	int32 Index;
	int32 Order;
};

struct FPendingPredicate
{
	int32 Index;
	int32 Depth;
};

class FVerticalGraphLayout
{
public:
	explicit FVerticalGraphLayout(FNexusSpatialQueryGraph& InGraph)
		: Graph(InGraph)
	{
		BuildConnections();
	}

	void Apply()
	{
		const int32 Root = Graph.Nodes.IndexOfByPredicate([](const FNexusSpatialGraphNode& Node)
		{
			return Node.Kind == ENode::Root;
		});
		int32 LastBranchColumn = 0;
		int32 BranchColumn = 0;
		int32 Bottom = RowSpacing;
		int32 ContextRow = RowSpacing;

		if (Root != INDEX_NONE)
		{
			Place(Root, 0, 0);
			int32 Branch = Next(Fallback, Root);
			while (IsUnplaced(Branch, ENode::Branch))
			{
				LastBranchColumn = BranchColumn;
				Place(Branch, BranchColumn, RowSpacing);
				int32 RightmostColumn = BranchColumn;
				int32 Stage = Next(Flow, Branch);
				int32 Row = 2 * RowSpacing;
				while (Graph.Nodes.IsValidIndex(Stage) && !Placed.Contains(Stage) &&
					(Graph.Nodes[Stage].Kind == ENode::Stage || Graph.Nodes[Stage].Kind == ENode::Result))
				{
					Place(Stage, BranchColumn, Row);
					Row = PlacePredicates(Stage, BranchColumn, Row, RightmostColumn) + RowSpacing;
					Stage = Next(Flow, Stage);
				}
				Bottom = FMath::Max(Bottom, Row);
				BranchColumn = RightmostColumn + 1;
				Branch = Next(Fallback, Branch);
			}
			Graph.Nodes[Root].Position.X = LastBranchColumn * ColumnSpacing / 2;
		}

		TArray<int32> Contexts;
		TArray<int32> Unconnected;
		for (int32 Index = 0; Index < Graph.Nodes.Num(); ++Index)
		{
			if (IsUnplaced(Index, ENode::Context))
			{
				Contexts.Add(Index);
			}
			else if (!Placed.Contains(Index) && Graph.Nodes[Index].Kind != ENode::Comment)
			{
				Unconnected.Add(Index);
			}
		}

		// Shared input definitions sit beside the execution columns and never interrupt their flow.
		Contexts.Sort([this](int32 Left, int32 Right)
		{
			const FNexusSpatialGraphNode& LeftNode = Graph.Nodes[Left];
			const FNexusSpatialGraphNode& RightNode = Graph.Nodes[Right];
			return LeftNode.InputId != RightNode.InputId ? LeftNode.InputId < RightNode.InputId : LeftNode.Id < RightNode.Id;
		});
		for (int32 Index : Contexts)
		{
			Place(Index, -1, ContextRow);
			ContextRow += RowSpacing;
		}

		// Drafts may contain disconnected or malformed nodes. Keep them visible and editable.
		Unconnected.Sort([this](int32 Left, int32 Right)
		{
			return Graph.Nodes[Left].Id < Graph.Nodes[Right].Id;
		});
		for (int32 Index = 0; Index < Unconnected.Num(); ++Index)
		{
			Place(Unconnected[Index], Index % UnconnectedColumns,
				Bottom + RowSpacing + Index / UnconnectedColumns * RowSpacing);
		}
		Graph.LayoutVersion = FNexusSpatialQueryGraph::CurrentLayoutVersion;
	}

private:
	void BuildConnections()
	{
		TMap<FGuid, int32> Indices;
		for (int32 Index = 0; Index < Graph.Nodes.Num(); ++Index)
		{
			// Duplicate identifiers are invalid but must never trap layout traversal.
			Indices.FindOrAdd(Graph.Nodes[Index].Id, Index);
		}
		for (const FNexusSpatialGraphLink& Link : Graph.Links)
		{
			const int32* From = Indices.Find(Link.From);
			const int32* To = Indices.Find(Link.To);
			if (!From || !To)
			{
				continue;
			}
			if (Link.FromPin == EPin::FallbackOut && Link.ToPin == EPin::FallbackIn)
			{
				Fallback.FindOrAdd(*From, *To);
			}
			else if (Link.FromPin == EPin::FlowOut && Link.ToPin == EPin::FlowIn)
			{
				Flow.FindOrAdd(*From, *To);
			}
			else if (Link.FromPin == EPin::PredicateOut && Link.ToPin == EPin::PredicateIn)
			{
				Predicates.FindOrAdd(*To).Add({*From, Link.Order});
			}
		}
		for (auto& Entry : Predicates)
		{
			Entry.Value.StableSort([](const FPredicateChild& Left, const FPredicateChild& Right)
			{
				return Left.Order < Right.Order;
			});
		}
	}

	static int32 Next(const TMap<int32, int32>& Connections, int32 Index)
	{
		const int32* Result = Connections.Find(Index);
		return Result ? *Result : INDEX_NONE;
	}

	bool IsUnplaced(int32 Index, ENode Kind) const
	{
		return Graph.Nodes.IsValidIndex(Index) && !Placed.Contains(Index) && Graph.Nodes[Index].Kind == Kind;
	}

	void Place(int32 Index, int32 Column, int32 Row)
	{
		Graph.Nodes[Index].Position = FIntPoint(Column * ColumnSpacing, Row);
		Placed.Add(Index);
	}

	void PushChildren(TArray<FPendingPredicate>& Pending, int32 Parent, int32 Depth) const
	{
		if (const TArray<FPredicateChild>* Children = Predicates.Find(Parent))
		{
			for (int32 Index = Children->Num() - 1; Index >= 0; --Index)
			{
				Pending.Add({(*Children)[Index].Index, Depth});
			}
		}
	}

	int32 PlacePredicates(int32 Parent, int32 Column, int32 Row, int32& RightmostColumn)
	{
		// Iterative depth-first traversal places the first child alongside its parent and
		// allocates subsequent sibling rows below each preceding subtree.
		TArray<FPendingPredicate> Pending;
		PushChildren(Pending, Parent, 1);
		int32 PreviousDepth = 0;
		while (!Pending.IsEmpty())
		{
			const FPendingPredicate Child = Pending.Pop(EAllowShrinking::No);
			if (!IsUnplaced(Child.Index, ENode::Stage))
			{
				continue;
			}
			if (Child.Depth <= PreviousDepth)
			{
				Row += RowSpacing;
			}
			Place(Child.Index, Column + Child.Depth, Row);
			RightmostColumn = FMath::Max(RightmostColumn, Column + Child.Depth);
			PreviousDepth = Child.Depth;
			PushChildren(Pending, Child.Index, Child.Depth + 1);
		}
		return Row;
	}

	FNexusSpatialQueryGraph& Graph;
	TMap<int32, int32> Fallback;
	TMap<int32, int32> Flow;
	TMap<int32, TArray<FPredicateChild>> Predicates;
	TSet<int32> Placed;
};
}

void LayoutSpatialGraphVertically(FNexusSpatialQueryGraph& Graph)
{
	FVerticalGraphLayout(Graph).Apply();
}
}
#endif
