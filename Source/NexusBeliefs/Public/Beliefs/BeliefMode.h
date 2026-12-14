#pragma once

#include "Beliefs/BeliefVector.h"

#include <cstdint>

namespace Nexus::Beliefs
{
struct FBeliefMode
{
	FBeliefVector PositionM{};
	double SigmaM = 0.0;
	double Weight = 0.0;
	std::uint64_t Node = 0;
	std::uint64_t Region = 0;

	[[nodiscard]] bool operator==(const FBeliefMode&) const noexcept = default;
};
}
