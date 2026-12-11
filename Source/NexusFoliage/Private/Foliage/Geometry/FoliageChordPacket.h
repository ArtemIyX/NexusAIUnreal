#pragma once

#include "Geometry/FoliageRayChord.h"
#include <array>
#include <span>

namespace Nexus::Foliage
{
struct FFoliageChordDirection;
struct FFoliagePlacement;
struct FFoliageProfile;
struct FFoliageVector;

class FFoliageChordPacket
{
public:
	static constexpr std::size_t Width = 4;
	[[nodiscard]] static std::array<FFoliageRayChord, Width> Solve(std::span<const FFoliagePlacement, Width> Placements,
		const FFoliageProfile& Profile, const FFoliageVector& From, const FFoliageChordDirection& Direction) noexcept;
};
}
