#include "GoapTransitionGroups.h"

#include "Goap/Data/Structs/GoapAction.h"
#include "GoapInsights.h"

#include <algorithm>
#include <bit>
#include <limits>

namespace Nexus::GOAP
{
void FGoapTransitionGroups::Prepare(const std::span<const FGoapAction>& Actions) noexcept
{
	NEXUSGOAP_CPU_SCOPE(NexusGOAP_PrepareTransitionGroups);
	static_assert(FGoapLimits::MaxActions <= std::numeric_limits<FIndex>::max());
	static_assert(std::has_single_bit(TableSize));
	bHasPrepared = true;
	FTable Table{};
	std::array<FIndex, FGoapLimits::MaxActions> Tail;
	for (std::size_t Index = 0; Index < Actions.size(); ++Index)
	{
		const FGoapAction& Action = Actions[Index];
		const std::size_t Slot = FindSlot(Actions, Action, Table);
		if (Slot == Table.size())
		{
			// A clustered table can fall back to the original scan.
			return;
		}
		const FIndex Current = static_cast<FIndex>(Index);
		NextAlternative[Index] = NoAlternative;
		if (Table[Slot] == 0)
		{
			Table[Slot] = static_cast<FIndex>(Index + 1);
			Representatives[RepresentativeCount++] = Current;
			Tail[Index] = Current;
			CommonTrue[Index] = Action.Precondition.RequiredTrue;
			CommonFalse[Index] = Action.Precondition.RequiredFalse;
		}
		else
		{
			const std::size_t First = Table[Slot] - 1;
			NextAlternative[Tail[First]] = Current;
			Tail[First] = Current;
			CommonTrue[First] &= Action.Precondition.RequiredTrue;
			CommonFalse[First] &= Action.Precondition.RequiredFalse;
			MaxRepeatedCost = std::max(MaxRepeatedCost, Action.Cost);
		}
	}
	constexpr std::size_t MinSavingsDivisor = 8;
	bIsWorthUsing = Actions.size() - RepresentativeCount >= Actions.size() / MinSavingsDivisor;
}

std::size_t FGoapTransitionGroups::FindSlot(
	const std::span<const FGoapAction>& Actions, const FGoapAction& Action, const FTable& Table) noexcept
{
	constexpr FGoapFactMask Mix = 0xbf58476d1ce4e5b9ULL;
	FGoapFactMask Hash = std::rotl(Action.Effect.SetMask, 27) ^ std::rotl(Action.Effect.ClearMask, 41)
					   ^ std::rotl(FGoapFactMask{Action.Cost}, 51);
	Hash = (Hash ^ (Hash >> 30)) * Mix;
	Hash ^= Hash >> 27;
	constexpr std::size_t SlotMask = TableSize - 1;
	std::size_t Slot = static_cast<std::size_t>(Hash) & SlotMask;
	for (std::size_t Probe = 0; Probe < ProbeLimit; ++Probe)
	{
		const FIndex Entry = Table[Slot];
		if (Entry == 0 || HasSameTransition(Actions[Entry - 1], Action))
		{
			return Slot;
		}
		Slot = (Slot + 1) & SlotMask;
	}
	return Table.size();
}

bool FGoapTransitionGroups::HasSameTransition(const FGoapAction& Left, const FGoapAction& Right) noexcept
{
	return Left.Effect.SetMask == Right.Effect.SetMask && Left.Effect.ClearMask == Right.Effect.ClearMask
		&& Left.Cost == Right.Cost;
}
}
