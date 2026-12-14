#include "AttentionHearingAdapter.h"

#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/Data/Structs/HearingReceptionResult.h"

namespace Nexus::Attention::Tests
{
std::optional<FAttentionCue> FAttentionHearingAdapter::TryCapture(const Hearing::FHearingPropagationResult& Propagation,
	const Hearing::FHearingReceptionResult& Reception, const FAttentionHearingEstimate& Estimate) noexcept
{
	if (Propagation.Status != Hearing::EHearingStatus::Ok
		|| Reception.Status != Hearing::EHearingReceptionStatus::Heard)
	{
		return std::nullopt;
	}

	return FAttentionCue{Estimate.Key, Estimate.Category, Propagation.ArrivalUs, Reception.SnrDb,
		Estimate.ExplanationFactor, Estimate.Direction, Estimate.Distance};
}
}
