#pragma once

#include "Attention/Data/AttentionTypes.h"

#include <cstddef>
#include <limits>

namespace Nexus::Attention
{
class FAttentionRules
{
public:
	static constexpr std::size_t MaxCapacity = 4096;
	static constexpr std::size_t QuadrantCount = 4;
	static constexpr double MaxMagnitude = 1.0e8;
	static constexpr FAttentionHabituation MaxHabituation = (std::numeric_limits<FAttentionHabituation>::max)();
	static constexpr FAttentionTimeUs MaxDelayUs = 60'000'000;
	static constexpr double UnitTolerance = 1.0e-6;
	static constexpr double MinHorizontalSquared = 1.0e-12;

	[[nodiscard]] static bool IsUnitFactor(double Value) noexcept;
	[[nodiscard]] static bool IsNumeric(double Value) noexcept;
};
}
