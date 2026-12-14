#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
// Provider positions and distances are metres; directions and normals are unitless.
// Route cost retains the existing distance/area/exposure weighted metric.
enum class ESpatialProviderCapability : std::uint64_t
{
	None = 0,
	BoundarySnapshot = std::uint64_t{1} << 0,
	Projection = std::uint64_t{1} << 1,
	Reachability = std::uint64_t{1} << 2,
	SolidRays = std::uint64_t{1} << 3,
};

// A local boundary snapshot advertises no projection or reachability execution.
[[nodiscard]] constexpr std::uint64_t ToMask(ESpatialProviderCapability Capability) noexcept
{
	return static_cast<std::uint64_t>(Capability);
}
}
