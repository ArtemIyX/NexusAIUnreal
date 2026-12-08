#pragma once

#include <compare>
#include <cstdint>
#include <limits>

namespace Nexus::StimulusBus
{
struct FStimulusSource
{
	static constexpr std::uint32_t AbsentIndex = (std::numeric_limits<std::uint32_t>::max)();

	std::uint32_t Index = AbsentIndex;
	std::uint32_t Generation = 0;

	[[nodiscard]] std::strong_ordering operator<=>(const FStimulusSource&) const = default;
};
}
