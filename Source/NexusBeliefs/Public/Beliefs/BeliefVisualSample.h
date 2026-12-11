#pragma once

#include <cstdint>

namespace Nexus::Beliefs
{
struct FBeliefVisualSample
{
	// Observer-local continuity only, scoped to the evidence stream and epoch.
	std::uint64_t Observation = 0;
	std::uint64_t RaySequence = 0;

	[[nodiscard]] bool operator==(const FBeliefVisualSample&) const noexcept = default;
};
}
