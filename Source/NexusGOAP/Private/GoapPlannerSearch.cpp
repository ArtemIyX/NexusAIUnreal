#include "Goap/GoapPlanner.h"

#include "GoapActionFilter.h"
#include "GoapExpansion.h"
#include "GoapInsights.h"
#include "GoapNode.h"

void FGoapPlanner::Search(const FGoapRequest& Request, FGoapWorkspace& Workspace, const std::span<FGoapActionId> Output,
	FGoapResult& Result, const FGoapActionFilter* const Filter) noexcept
{
	NEXUSGOAP_CPU_SCOPE(NexusGOAP_Search);
	Workspace.Admit({Request.InitialState}, Workspace.FindVisitedSlot(Request.InitialState, 0));
	while (Workspace.HasOpen())
	{
		const std::size_t NodeIndex = Workspace.PopOpen();
		const FGoapWorkspace::FNode& Node = Workspace.Nodes[NodeIndex];
		if (Workspace.Visited[Node.VisitedSlot] != NodeIndex)
		{
			++Result.Counters.StaleNodesPopped;
			continue;
		}
		if (Matches(Node.State, Request.Goal))
		{
			Publish(Workspace, NodeIndex, Output, Result);
			break;
		}
		if (Node.GetDepth() == Request.Limits.MaxDepth)
		{
			++Result.Counters.DepthCappedNodes;
			continue;
		}
		const FExpansion Expansion{
			Request, Workspace, Result.Counters, NodeIndex, Node.State, Node.GetCost(), Node.GetDepth() + 1};
		if (!Expand(Expansion, Filter))
		{
			Result.Status = EGoapStatus::NodeBudgetExceeded;
			break;
		}
	}
	Result.Counters.AdmittedNodes = Workspace.NodeCount;
}

void FGoapPlanner::SearchWide(const FGoapRequest& Request, FGoapWorkspace& Workspace,
	const std::span<FGoapActionId> Output, FGoapResult& Result) noexcept
{
	const FGoapActionFilter Filter{Request.Actions};
	Search(Request, Workspace, Output, Result, &Filter);
}
