#pragma once

#include "Beliefs/BeliefNavigationStatus.h"

#include <cstddef>

namespace Nexus::Beliefs
{
struct FBeliefNavNeighbours
{
	EBeliefNavigationStatus Status = EBeliefNavigationStatus::Unknown;
	std::size_t Count = 0;
};
}
