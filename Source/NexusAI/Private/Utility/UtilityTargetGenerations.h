#pragma once

#include "Utility/UtilityTargetKey.h"
#include "Utility/Profile/UtilityProfileError.h"

#include <array>

namespace Nexus::Utility
{
class FUtilityTargetGenerations
{
public:
	// Bound to one component registration. Accepted generations never expire during that registration.
	static constexpr FUtilityIndex MaxSubjects = 256;

	[[nodiscard]] FUtilityProfileError Record(FUtilityTargetKey Key) noexcept;

private:
	std::array<FUtilityTargetKey, MaxSubjects> Subjects{};
	FUtilityIndex Count = 0;
};
}
