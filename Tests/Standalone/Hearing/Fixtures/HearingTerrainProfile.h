#pragma once

#include "Hearing/Data/Enums/HearingTerrainQuality.h"

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>

namespace Nexus::Hearing::Tests
{
struct FHearingTerrainProfile
{
	static constexpr std::size_t Sectors = 16;

	std::array<std::int16_t, Sectors> HorizonCentiDeg{};
	std::uint16_t HiddenMarginCentiDeg = 0;
	std::uint16_t GroundLossCentiDb = 0;
	std::uint16_t VegetationLossCentiDb = 0;
	EHearingTerrainQuality Quality = EHearingTerrainQuality::CompleteHorizon;

	[[nodiscard]] std::strong_ordering operator<=>(const FHearingTerrainProfile&) const = default;
};
}
