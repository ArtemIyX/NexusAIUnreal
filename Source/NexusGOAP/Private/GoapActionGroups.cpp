#include "GoapActionGroups.h"

#include "Goap/Data/Structs/GoapAction.h"
#include "Goap/Data/Structs/GoapRequest.h"
#include "GoapInsights.h"

#include <algorithm>
#include <bit>
#include <limits>

namespace Nexus::GOAP
{
FGoapActionGroups::FGoapActionGroups(const std::span<const FGoapAction>& Actions) noexcept
{
	NEXUSGOAP_CPU_SCOPE(NexusGOAP_PrepareActionGroups);
	static_assert(FGoapLimits::MaxActions <= std::numeric_limits<FIndex>::max());
	static_assert(std::has_single_bit(TableSize));
	FTable Table{};
	for (std::size_t Index = 0; Index < Actions.size(); ++Index)
	{
		const FGoapAction& Action = Actions[Index];
		const std::size_t Slot = FindSlot(Actions, Action, Table);
		if (Slot == Table.size())
		{
			// A clustered table can fall back to the original scan without changing the search.
			return;
		}
		const bool bIsDuplicate = Table[Slot] != 0;
		Duplicates[Index] = bIsDuplicate;
		if (bIsDuplicate)
		{
			MaxDuplicateCost = std::max(MaxDuplicateCost, Action.Cost);
		}
		else
		{
			Table[Slot] = static_cast<FIndex>(Index + 1);
			Representatives[RepresentativeCount++] = static_cast<FIndex>(Index);
		}
	}
	constexpr std::size_t MinSavingsDivisor = 8;
	bIsWorthUsing = Actions.size() - RepresentativeCount >= Actions.size() / MinSavingsDivisor;
}

bool FGoapActionGroups::ShouldPrepare(const FGoapRequest& Request) noexcept
{
	// Preparation needs enough candidate work and room to expand multiple nodes.
	constexpr std::size_t MinActions = 32;
	constexpr std::size_t MinDepth = 4;
	constexpr std::size_t MinNodes = 16;
	return Request.Actions.size() >= MinActions && Request.Limits.MaxDepth >= MinDepth
		&& Request.Limits.NodeBudget >= MinNodes;
}

std::size_t FGoapActionGroups::FindSlot(
	const std::span<const FGoapAction>& Actions, const FGoapAction& Action, const FTable& Table) noexcept
{
	constexpr FGoapFactMask Mix = 0xbf58476d1ce4e5b9ULL;
	FGoapFactMask Hash = Action.Precondition.RequiredTrue ^ std::rotl(Action.Precondition.RequiredFalse, 13)
					   ^ std::rotl(Action.Effect.SetMask, 27) ^ std::rotl(Action.Effect.ClearMask, 41)
					   ^ std::rotl(FGoapFactMask{Action.Cost}, 51);
	Hash = (Hash ^ (Hash >> 30)) * Mix;
	Hash ^= Hash >> 27;
	constexpr std::size_t SlotMask = TableSize - 1;
	std::size_t Slot = static_cast<std::size_t>(Hash) & SlotMask;
	for (std::size_t Probe = 0; Probe < ProbeLimit; ++Probe)
	{
		const FIndex Entry = Table[Slot];
		if (Entry == 0 || IsEquivalent(Actions[Entry - 1], Action))
		{
			return Slot;
		}
		Slot = (Slot + 1) & SlotMask;
	}
	return Table.size();
}

bool FGoapActionGroups::IsEquivalent(const FGoapAction& Left, const FGoapAction& Right) noexcept
{
	return Left.Precondition.RequiredTrue == Right.Precondition.RequiredTrue
		&& Left.Precondition.RequiredFalse == Right.Precondition.RequiredFalse
		&& Left.Effect.SetMask == Right.Effect.SetMask && Left.Effect.ClearMask == Right.Effect.ClearMask
		&& Left.Cost == Right.Cost;
}
}
