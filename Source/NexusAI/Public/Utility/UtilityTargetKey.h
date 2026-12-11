#pragma once

#include "Utility/UtilityTypes.h"
#include <compare>

namespace Nexus::Utility
{
struct FUtilityTargetKey
{
	FUtilitySubjectId Subject = 0;
	std::uint32_t Generation = 0;
	[[nodiscard]] std::strong_ordering operator<=>(const FUtilityTargetKey&) const = default;
};
}
