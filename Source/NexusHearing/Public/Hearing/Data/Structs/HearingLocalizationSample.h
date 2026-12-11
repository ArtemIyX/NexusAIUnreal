#pragma once

#include "Hearing/Data/HearingTypes.h"
#include "Hearing/Data/Structs/HearingPosition.h"

#include <optional>

namespace Nexus::Hearing
{
// Perception-owned inputs sampled together for the propagation request.
struct FHearingLocalizationSample
{
	FHearingPosition ListenerOriginM{};
	// The outdoor direct-path endpoint or an indoor acoustic outlet.
	std::optional<FHearingPosition> PerceivedEndpointM{};
	FHearingTimeUs SampleUs = 0;
	std::uint64_t ListenerSeed = 0;
	std::uint64_t CueOrdinal = 0;
};
}
