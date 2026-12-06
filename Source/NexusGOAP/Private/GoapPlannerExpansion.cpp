#include "Goap/GoapPlanner.h"

#include "Goap/Data/Structs/GoapAction.h"
#include "GoapActionFilter.h"
#include "GoapActionGroups.h"
#include "Data/Structs/GoapExpansion.h"
#include "GoapInsights.h"
#include "Data/Structs/GoapNode.h"

#include <bit>

namespace Nexus::GOAP
{
bool FGoapPlanner::Expand(const FExpansion& Expansion, const FGoapActionFilter* const Filter) noexcept
{
	++Expansion.Counters.ExpandedNodes;
	if (Filter != nullptr)
	{
		return ExpandFiltered(Expansion, *Filter);
	}
	NEXUSGOAP_CPU_SCOPE(NexusGOAP_ExpandScalar);
	for (const FGoapAction& Action : Expansion.Request.Actions)
	{
		if (Matches(Expansion.State, Action.Precondition) && !TryAdmit(Expansion, Action))
		{
			return false;
		}
	}
	return true;
}

bool FGoapPlanner::ExpandCoalesced(const FExpansion& Expansion, const FGoapActionGroups& Groups) noexcept
{
	NEXUSGOAP_CPU_SCOPE(NexusGOAP_ExpandCoalesced);
	++Expansion.Counters.ExpandedNodes;
	const std::span<const FGoapAction> Actions = Expansion.Request.Actions;
	const FGoapPlanCost Remaining = Expansion.Request.Limits.MaxCost - Expansion.Cost;
	if (Groups.CanSkipAllDuplicates(Remaining))
	{
		for (const FGoapActionGroups::FIndex Index : Groups.GetRepresentatives())
		{
			const FGoapAction& Action = Actions[Index];
			if (Matches(Expansion.State, Action.Precondition) && !TryAdmit(Expansion, Action))
			{
				return false;
			}
		}
		return true;
	}

	for (std::size_t Index = 0; Index < Actions.size(); ++Index)
	{
		const FGoapAction& Action = Actions[Index];
		// Expensive equivalents still count as cost prunes at their original positions.
		if (Groups.IsDuplicate(Index) && Action.Cost <= Remaining)
		{
			continue;
		}
		if (Matches(Expansion.State, Action.Precondition) && !TryAdmit(Expansion, Action))
		{
			return false;
		}
	}
	return true;
}

bool FGoapPlanner::ExpandFiltered(const FExpansion& Expansion, const FGoapActionFilter& Filter) noexcept
{
	NEXUSGOAP_CPU_SCOPE(NexusGOAP_ExpandAvx2);
	FGoapActionFilter::FMatchWords Matches;
	{
		NEXUSGOAP_CPU_SCOPE(NexusGOAP_FilterActions);
		Filter.CollectMatches(Expansion.State, Matches);
	}
	return AdmitMatchingActions(Expansion, std::span<const std::uint64_t>{Matches}.first(Filter.GetWordCount()));
}

bool FGoapPlanner::AdmitMatchingActions(
	const FExpansion& Expansion, const std::span<const std::uint64_t> Matches) noexcept
{
	for (std::size_t Word = 0; Word < Matches.size(); ++Word)
	{
		FGoapActionFilter::FMatchWord Pending = Matches[Word];
		while (Pending != 0)
		{
			const std::size_t ActionIndex =
				Word * FGoapActionFilter::BitsPerWord + static_cast<std::size_t>(std::countr_zero(Pending));
			if (!TryAdmit(Expansion, Expansion.Request.Actions[ActionIndex]))
			{
				return false;
			}
			Pending &= Pending - 1;
		}
	}
	return true;
}

bool FGoapPlanner::TryAdmit(const FExpansion& Expansion, const FGoapAction& Action) noexcept
{
	NEXUSGOAP_CPU_DETAIL_SCOPE(NexusGOAP_TryAdmit);
	const FGoapFactMask NextState = (Expansion.State & ~Action.Effect.ClearMask) | Action.Effect.SetMask;
	if (NextState == Expansion.State)
	{
		return true;
	}
	const FGoapRequest& Request = Expansion.Request;
	if (Action.Cost > Request.Limits.MaxCost - Expansion.Cost)
	{
		++Expansion.Counters.CostPrunedTransitions;
		return true;
	}
	const FGoapPlanCost NextCost = Expansion.Cost + Action.Cost;
	FGoapWorkspace& Workspace = Expansion.Workspace;
	const std::size_t Slot = Workspace.FindVisitedSlot(NextState, Expansion.NextDepth);
	const FGoapWorkspace::FIndex Best = Workspace.Visited[Slot];
	if (Best != FGoapWorkspace::NoNode && (Workspace.bUsesFifo || Workspace.Nodes[Best].GetCost() <= NextCost))
	{
		return true;
	}
	if (Workspace.NodeCount == Request.Limits.NodeBudget)
	{
		return false;
	}
	Workspace.Admit({NextState, FGoapWorkspace::FNode::PackPriority(NextCost, Expansion.NextDepth), Action.Id,
						static_cast<FGoapWorkspace::FIndex>(Expansion.ParentIndex)},
		Slot);
	return true;
}
}
