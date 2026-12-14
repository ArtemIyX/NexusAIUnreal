#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialCoverMaterial
{
	std::uint64_t Material = 0;
	std::uint8_t Protection = 0; // 0 is no ballistic protection; 255 is the top authored grade.
};
}
