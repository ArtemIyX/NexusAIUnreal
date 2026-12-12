#pragma once

#include <cstddef>

namespace Nexus::Spatial
{
struct FSpatialLimits
{
	static constexpr std::size_t MaxBoundaries = 4'096;
	static constexpr std::size_t MaxNavBytes = 256 * 1024;
	static constexpr std::size_t MaxRays = 256;
	static constexpr std::size_t MaxDestinations = 256;
	static constexpr std::size_t MaxSearchNodes = 2'048;
	static constexpr std::size_t MaxPhysicsTickets = 64;
};
}
