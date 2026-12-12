#pragma once

#include <cstddef>

namespace Nexus::Spatial
{
struct FSpatialQueryServiceRayMember
{
	std::size_t Slot = 0;
	std::size_t Offset = 0;
	std::size_t Count = 0;
};
}
