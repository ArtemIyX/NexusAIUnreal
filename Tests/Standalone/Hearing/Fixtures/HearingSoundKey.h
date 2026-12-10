#pragma once

#include "Hearing/Data/HearingTypes.h"

#include <compare>

namespace Nexus::Hearing::Tests
{
struct FHearingSoundKey
{
	std::uint64_t Frame = 0;
	FHearingCount Row = 0;

	[[nodiscard]] std::strong_ordering operator<=>(const FHearingSoundKey&) const = default;
};
}
