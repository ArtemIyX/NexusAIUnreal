#pragma once

#include "Math/Box.h"

#include <cstddef>
#include <cstdint>

class UWorld;

namespace Nexus::Perception
{
struct FBeliefRecastRequest
{
	UWorld* World = nullptr;
	std::uint64_t Revision = 0;
	FBox BoundsCm{ForceInit};
	double SpacingCm = 150.0;
	double SearchHeightCm = 150.0;
	std::size_t MaxCells = 1024;
	std::size_t MaxPreparedBytes = 256 * 1024;
};
}
