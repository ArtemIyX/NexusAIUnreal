#pragma once

#include <compare>
#include <cstdint>

namespace Nexus::Hearing::Tests
{
struct FHearingListenerKey
{
	std::uint32_t Id = 0;
	std::uint32_t Generation = 0;

	[[nodiscard]] std::strong_ordering operator<=>(const FHearingListenerKey&) const = default;
};
}
