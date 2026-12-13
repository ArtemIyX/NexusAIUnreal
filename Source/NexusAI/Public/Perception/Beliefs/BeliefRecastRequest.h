#pragma once

#include "Beliefs/BeliefNavigationSnapshot.h"
#include "Math/Box.h"

#include <cstddef>
#include <cstdint>

class UWorld;

namespace Nexus::Perception
{
struct FBeliefRecastRequest
{
	UWorld* World = nullptr;
	Beliefs::FBeliefNavigationKey Key;
	FBox BoundsCm{ForceInit};
	double SpacingCm = 150.0;
	double SearchHeightCm = 150.0;
	std::size_t MaxCells = 1024;
	// Combined candidate extraction storage and pure factory peak; excludes previous publications, caller leases and engine-owned world/delegate heaps.
	std::size_t MaxPreparedBytes = 256 * 1024;
};
}
