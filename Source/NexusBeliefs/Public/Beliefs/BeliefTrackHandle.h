#pragma once

#include "Beliefs/BeliefTypes.h"

namespace Nexus::Beliefs
{
struct FBeliefTrackHandle
{
	std::uint32_t Slot = 0;
	FBeliefGeneration Generation = 0;

	[[nodiscard]] bool operator==(const FBeliefTrackHandle&) const noexcept = default;
};
}
