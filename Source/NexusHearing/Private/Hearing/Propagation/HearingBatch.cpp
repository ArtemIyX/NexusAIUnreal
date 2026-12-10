#include "Hearing/Hearing.h"

#include "HearingPrepared.h"
#include "Hearing/Data/Structs/HearingPair.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"

#include <functional>

namespace Nexus::Hearing
{
EHearingStatus FHearing::EvaluateBatch(
	const std::span<const FHearingPair> Pairs, const std::span<FHearingPropagationResult> Output) const noexcept
{
	if (!Prepared)
	{
		return EHearingStatus::Uninitialized;
	}
	if (Pairs.size() > Prepared->GetConfig().MaxPairs)
	{
		return EHearingStatus::PairLimit;
	}
	if (Output.size() < Pairs.size())
	{
		return EHearingStatus::OutputTooSmall;
	}
	if (Pairs.empty())
	{
		return EHearingStatus::Ok;
	}
	const std::less<const void*> Before;
	if (Before(Pairs.data(), Output.data() + Pairs.size()) && Before(Output.data(), Pairs.data() + Pairs.size()))
	{
		return EHearingStatus::OverlappingOutput;
	}
	for (std::size_t Index = 0; Index < Pairs.size(); ++Index)
	{
		Output[Index] = EvaluatePair(Pairs[Index]);
	}
	return EHearingStatus::Ok;
}
} // namespace Nexus::Hearing
