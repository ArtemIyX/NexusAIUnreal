#pragma once

#include <cstddef>

namespace Nexus::Perception
{
struct FBeliefHostCounters
{
	std::size_t PreparedBytes = 0;
	std::size_t HearingCaptured = 0;
	std::size_t HearingUnknown = 0;
	std::size_t HearingRejected = 0;
	std::size_t HearingCancelled = 0;
	std::size_t HearingExpired = 0;
	std::size_t HearingUnmatched = 0;
	std::size_t VisionIgnored = 0;
	std::size_t CapacityFailures = 0;
	std::size_t DeferredEvidenceRows = 0;
	std::size_t PendingHearingHighWater = 0;
};
}
