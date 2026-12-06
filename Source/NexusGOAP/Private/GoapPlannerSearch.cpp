#include "Goap/GoapPlanner.h"

#include "GoapActionFilter.h"
#include "GoapActionGroups.h"
#include "Data/Structs/GoapExpansion.h"
#include "GoapInsights.h"
#include "Data/Structs/GoapNode.h"
#include "GoapTransitionGroups.h"

#include <type_traits>

namespace Nexus::GOAP
{
template <typename FActionMatcher>
void FGoapPlanner::RunSearch(const FGoapRequest& Request, FGoapWorkspace& Workspace,
	const std::span<FGoapActionId> Output, FGoapResult& Result, FActionMatcher* const Matcher) noexcept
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
		bool bHasExpanded;
		if constexpr (std::is_same_v<FActionMatcher, const FGoapActionGroups>)
		{
			bHasExpanded = ExpandCoalesced(Expansion, *Matcher);
		}
		else if constexpr (std::is_same_v<FActionMatcher, FGoapTransitionGroups>)
		{
			bHasExpanded = ExpandTransitions(Expansion, *Matcher);
		}
		else
		{
			bHasExpanded = Expand(Expansion, Matcher);
		}
		if (!bHasExpanded)
		{
			Result.Status = EGoapStatus::NodeBudgetExceeded;
			break;
		}
	}
	Result.Counters.AdmittedNodes = Workspace.NodeCount;
}

void FGoapPlanner::Search(const FGoapRequest& Request, FGoapWorkspace& Workspace, const std::span<FGoapActionId> Output,
	FGoapResult& Result, const FGoapActionFilter* const Filter) noexcept
{
	RunSearch(Request, Workspace, Output, Result, Filter);
}

void FGoapPlanner::SearchWide(const FGoapRequest& Request, FGoapWorkspace& Workspace,
	const std::span<FGoapActionId> Output, FGoapResult& Result) noexcept
{
	const FGoapActionFilter Filter{Request.Actions};
	Search(Request, Workspace, Output, Result, &Filter);
}

void FGoapPlanner::SearchCoalesced(const FGoapRequest& Request, FGoapWorkspace& Workspace,
	const std::span<FGoapActionId> Output, FGoapResult& Result, const FGoapActionGroups& Groups) noexcept
{
	RunSearch(Request, Workspace, Output, Result, &Groups);
}

void FGoapPlanner::SearchWithTransitionGroups(const FGoapRequest& Request, FGoapWorkspace& Workspace,
	const std::span<FGoapActionId> Output, FGoapResult& Result) noexcept
{
	FGoapTransitionGroups Groups;
	RunSearch(Request, Workspace, Output, Result, &Groups);
}
}
