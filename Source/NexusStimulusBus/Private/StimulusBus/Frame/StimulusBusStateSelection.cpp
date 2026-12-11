#include "StimulusBus/Frame/StimulusBusState.h"

#include "StimulusBus/StimulusBusInsights.h"

#include <algorithm>

namespace Nexus::StimulusBus
{
bool FStimulusBusState::HasHigherRank(
	const FStimulusRankedCandidate& Left, const FStimulusRankedCandidate& Right) noexcept
{
	if (Left.Priority != Right.Priority)
	{
		return Left.Priority > Right.Priority;
	}
	if (Left.Category != Right.Category)
	{
		return Left.Category < Right.Category;
	}
	if (Left.Strength != Right.Strength)
	{
		return Left.Strength > Right.Strength;
	}
	return Left.ChronologicalIndex < Right.ChronologicalIndex;
}

void FStimulusBusState::PrepareRanking() noexcept
{
	NEXUSSTIMULUSBUS_CPU_SCOPE(NexusStimulusBus_RankScratch);
	RankedCandidates.clear();
	std::fill_n(Retained.begin(), Candidates.size(), std::uint8_t{0});
	for (std::size_t Index = 0; Index < Candidates.size(); ++Index)
	{
		const FStimulusLaneRow& Row = *Candidates[Index].Row;
		RankedCandidates.push_back({static_cast<FStimulusCount>(Index), Row.Event.PayloadLength,
			Row.Event.Input.Strength, Row.Priority, Row.Event.Input.Key.Category});
	}
}

bool FStimulusBusState::TrySelectRankedPrefix(const std::size_t Count) noexcept
{
	NEXUSSTIMULUSBUS_CPU_SCOPE(NexusStimulusBus_TopK);
	const RuntimeSupport::FBuffer<FStimulusRankedCandidate>::iterator End =
		RankedCandidates.begin() + static_cast<std::ptrdiff_t>(Count);
	{
		NEXUSSTIMULUSBUS_CPU_SCOPE(NexusStimulusBus_RankPartition);
		std::nth_element(RankedCandidates.begin(), End, RankedCandidates.end(), HasHigherRank);
	}

	// Every prefix of the top K fits if their total fits, regardless of rank order.
	FStimulusCount RemainingBytes = Config.OutputBytes;
	for (RuntimeSupport::FBuffer<FStimulusRankedCandidate>::const_iterator It = RankedCandidates.begin(); It != End;
		++It)
	{
		if (It->PayloadLength > RemainingBytes)
		{
			return false;
		}
		RemainingBytes -= It->PayloadLength;
	}
	for (RuntimeSupport::FBuffer<FStimulusRankedCandidate>::const_iterator It = RankedCandidates.begin(); It != End;
		++It)
	{
		Retained[It->ChronologicalIndex] = 1;
	}
	Sealed.Frame.Stats.DroppedForEventCap = static_cast<FStimulusCount>(RankedCandidates.size() - Count);
	return true;
}

void FStimulusBusState::SortRankedCandidates(const std::size_t PrefixCount) noexcept
{
	NEXUSSTIMULUSBUS_CPU_SCOPE(NexusStimulusBus_RankSort);
	const RuntimeSupport::FBuffer<FStimulusRankedCandidate>::iterator Split =
		RankedCandidates.begin() + static_cast<std::ptrdiff_t>(PrefixCount);
	// An existing partition puts every member of the first range ahead of the second.
	std::sort(RankedCandidates.begin(), Split, HasHigherRank);
	std::sort(Split, RankedCandidates.end(), HasHigherRank);
}

void FStimulusBusState::SelectRankedGreedy() noexcept
{
	NEXUSSTIMULUSBUS_CPU_SCOPE(NexusStimulusBus_GreedySelection);
	FStimulusFrameStats& Stats = Sealed.Frame.Stats;
	FStimulusCount RemainingBytes = Config.OutputBytes;
	FStimulusCount Selected = 0;
	for (std::size_t Index = 0; Index < RankedCandidates.size(); ++Index)
	{
		if (Selected == Config.OutputEvents)
		{
			Stats.DroppedForEventCap = static_cast<FStimulusCount>(RankedCandidates.size() - Index);
			return;
		}
		const FStimulusRankedCandidate& Candidate = RankedCandidates[Index];
		if (Candidate.PayloadLength > RemainingBytes)
		{
			++Stats.DroppedForByteCap;
			continue;
		}
		RemainingBytes -= Candidate.PayloadLength;
		Retained[Candidate.ChronologicalIndex] = 1;
		++Selected;
	}
}

void FStimulusBusState::CompactCandidates() noexcept
{
	NEXUSSTIMULUSBUS_CPU_SCOPE(NexusStimulusBus_ChronologicalCompact);
	std::size_t Selected = 0;
	for (std::size_t Index = 0; Index < Candidates.size(); ++Index)
	{
		if (Retained[Index] != 0)
		{
			Candidates[Selected] = Candidates[Index];
			++Selected;
		}
	}
	Candidates.resize(Selected);
}

void FStimulusBusState::SelectCandidates() noexcept
{
	NEXUSSTIMULUSBUS_CPU_SCOPE(NexusStimulusBus_Retention);
	if (Config.OutputEvents == 0)
	{
		Sealed.Frame.Stats.DroppedForEventCap = static_cast<FStimulusCount>(Candidates.size());
		Candidates.clear();
		return;
	}

	PrepareRanking();
	const std::size_t Count = (std::min)(Candidates.size(), static_cast<std::size_t>(Config.OutputEvents));
	if (Count == Candidates.size() || !TrySelectRankedPrefix(Count))
	{
		SortRankedCandidates(Count);
		SelectRankedGreedy();
	}
	CompactCandidates();
}
}
