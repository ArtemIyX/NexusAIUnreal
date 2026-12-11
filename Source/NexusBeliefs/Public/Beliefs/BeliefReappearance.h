#pragma once

#include "Beliefs/BeliefVector.h"

#include <cstdint>

namespace Nexus::Beliefs
{
struct FBeliefReappearance
{
	FBeliefVector PositionM{};
	double Weight = 0.0;
	std::uint64_t Node = 0;
};
}
