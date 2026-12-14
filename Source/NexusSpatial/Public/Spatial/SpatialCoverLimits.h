#pragma once

#include <cstddef>

namespace Nexus::Spatial
{
struct FSpatialCoverLimits
{
	static constexpr std::size_t MaxSamples = 128;
	static constexpr std::size_t MaxMaterials = 64;
	static constexpr std::size_t Directions = 16;
};
}
