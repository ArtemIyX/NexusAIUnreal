#pragma once

#include "Attention/Data/Enums/AttentionBand.h"
#include "Attention/Data/Structs/AttentionCognitive.h"
#include "Attention/Data/Structs/AttentionReflex.h"

#include <cstddef>
#include <optional>

namespace Nexus::Attention::Tests
{
struct FAttentionHearingObservation
{
	std::size_t WorkIndex = 0;
	FAttentionTimeUs ArrivalUs = 0;
	FAttentionTimeUs SampleUs = 0;
	FAttentionTimeUs ReflexDeliveredUs = 0;
	FAttentionTimeUs CognitiveDeliveredUs = 0;
	std::uint64_t StateDigest = 0;
	EAttentionBand Band = EAttentionBand::None;
	bool bIsHeard = false;
	std::optional<FAttentionReflex> Reflex;
	std::optional<FAttentionCognitive> Cognitive;

	[[nodiscard]] bool operator==(const FAttentionHearingObservation&) const noexcept = default;
};
}
