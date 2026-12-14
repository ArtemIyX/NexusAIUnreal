#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialPathProfile
{
	static constexpr std::size_t AreaCount = 64;
	static constexpr float MinAreaFactor = 0.125F;
	static constexpr float MaxAreaFactor = 8.0F;
	static constexpr float MaxExposureWeight = 64.0F;

	FSpatialPathProfile() noexcept { AreaFactors.fill(1.0F); }
	[[nodiscard]] static NEXUSSPATIAL_API FSpatialPathProfile MinExposure(float Weight = 4.0F) noexcept;
	[[nodiscard]] NEXUSSPATIAL_API bool IsValid() const noexcept;
	[[nodiscard]] bool Allows(std::uint8_t Area) const noexcept { return Area < AreaCount && (ForbiddenAreas & (1ULL << Area)) == 0; }
	[[nodiscard]] bool operator==(const FSpatialPathProfile&) const noexcept = default;

	std::array<float, AreaCount> AreaFactors;
	std::uint64_t ForbiddenAreas = 0;
	float MinFactor = 1.0F;
	float ExposureWeight = 0.0F;
};
}
