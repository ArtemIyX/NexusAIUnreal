#include "Goap/GoapPlanner.h"

#include "Goap/Data/Structs/GoapAction.h"
#include "GoapActionFilter.h"
#include "Data/Structs/GoapExpansion.h"
#include "GoapInsights.h"
#include "GoapTransitionGroups.h"

namespace Nexus::GOAP
{
bool FGoapPlanner::ExpandTransitions(const FExpansion& Expansion, FGoapTransitionGroups& Groups) noexcept
{
	// A search that stops after the root does not spend time preparing the fallback.
	if (Expansion.ParentIndex == 0)
	{
		return Expand(Expansion, nullptr);
	}
	if (!Groups.HasPrepared())
	{
		Groups.Prepare(Expansion.Request.Actions);
	}
	if (!Groups.IsWorthUsing())
	{
		return Expand(Expansion, nullptr);
	}

	NEXUSGOAP_CPU_SCOPE(NexusGOAP_ExpandTransitionGroups);
	++Expansion.Counters.ExpandedNodes;
	const std::span<const FGoapAction> Actions = Expansion.Request.Actions;
	const FGoapPlanCost Remaining = Expansion.Request.Limits.MaxCost - Expansion.Cost;
	const bool bAllRepeatsAffordable = Groups.CanSkipAllDuplicates(Remaining);
	constexpr std::size_t WordBits = FGoapActionFilter::BitsPerWord;
	FGoapActionFilter::FMatchWords Candidates{};
	{
		NEXUSGOAP_CPU_DETAIL_SCOPE(NexusGOAP_SelectTransitionAlternatives);
		for (const FGoapTransitionGroups::FIndex First : Groups.GetRepresentatives())
		{
			if (!Matches(Expansion.State, Groups.GetCommonPrecondition(First)))
			{
				continue;
			}
			const bool bAffordable = bAllRepeatsAffordable || Actions[First].Cost <= Remaining;
			for (FGoapTransitionGroups::FIndex Index = First; Index != FGoapTransitionGroups::NoAlternative;
				Index = Groups.GetNextAlternative(Index))
			{
				if (!Matches(Expansion.State, Actions[Index].Precondition))
				{
					continue;
				}
				Candidates[Index / WordBits] |= std::uint64_t{1} << (Index % WordBits);
				if (bAffordable)
				{
					break;
				}
			}
		}
	}
	// Replaying in input order preserves action ties, per-action cost prunes and budget stops.
	const std::size_t WordCount = (Actions.size() + WordBits - 1) / WordBits;
	return AdmitMatchingActions(Expansion, std::span<const std::uint64_t>{Candidates}.first(WordCount));
}
}
