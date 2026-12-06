#include "Hfsm/HfsmReadyFilter.h"

namespace Nexus::HFSM
{
std::optional<FHfsmReadyMask> FHfsmReadyFilter::GetReadyMask(const FHfsmReadinessBatch& Batch) noexcept
{
	const std::size_t Count = Batch.Events.size();
	if (Count != Batch.EventInterests.size() || Count > MaxAgents)
	{
		return std::nullopt;
	}

	const FHfsmReadyMask ValidBits = Count == MaxAgents ? ~FHfsmReadyMask{0} : (FHfsmReadyMask{1} << Count) - 1;
	const FHfsmReadyMask MustStep = Batch.MustStep & ValidBits;
	if (MustStep == ValidBits)
	{
		return MustStep;
	}

	return MustStep | MatchEvents(Batch);
}

FHfsmReadyMask FHfsmReadyFilter::MatchEvents(const FHfsmReadinessBatch& Batch) noexcept
{
	FHfsmReadyMask Matches = 0;
	for (std::size_t Index = 0; Index < Batch.Events.size(); ++Index)
	{
		const bool bMatches = (Batch.Events[Index] & Batch.EventInterests[Index]) != 0;
		Matches |= static_cast<FHfsmReadyMask>(bMatches) << Index;
	}
	return Matches;
}
}
