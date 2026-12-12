#pragma once

#include "Spatial/SpatialStatus.h"
#include <cstddef>

namespace Nexus::Spatial
{
struct FSpatialPoll
{
	ESpatialStatus Status = ESpatialStatus::InvalidInput;
	std::size_t Count = 0;
};
}
