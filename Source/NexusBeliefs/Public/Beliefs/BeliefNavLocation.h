#pragma once

#include "Beliefs/BeliefVector.h"

#include <cstdint>

namespace Nexus::Beliefs
{
struct FBeliefNavLocation
{
	FBeliefVector PositionM{};
	std::uint64_t Node = 0;
	std::uint64_t Region = 0;
	// When nonzero, movement is partway along the edge to this node.
	std::uint64_t Destination = 0;
};
}
