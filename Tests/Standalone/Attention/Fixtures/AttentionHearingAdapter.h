#pragma once

#include "AttentionHearingEstimate.h"

#include <optional>

namespace Nexus::Hearing
{
struct FHearingPropagationResult;
struct FHearingReceptionResult;
}

namespace Nexus::Attention::Tests
{
class FAttentionHearingAdapter
{
public:
	[[nodiscard]] static std::optional<FAttentionCue> TryCapture(const Hearing::FHearingPropagationResult& Propagation,
		const Hearing::FHearingReceptionResult& Reception, const FAttentionHearingEstimate& Estimate) noexcept;
};
}
