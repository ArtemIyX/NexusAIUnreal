#pragma once
#include "AIRuntime/RuntimeBlackboardBindings.h"
#include <bit>
#include <cmath>

namespace Nexus::AIRuntime
{
inline double RuntimeBlackboardNumericValue(Blackboard::EBlackboardValueType Type, std::uint32_t Bits) noexcept
{
	if (Type == Blackboard::EBlackboardValueType::Bool) { return Bits ? 1.0 : 0.0; }
	if (Type == Blackboard::EBlackboardValueType::Int32) { return static_cast<double>(std::bit_cast<std::int32_t>(Bits)); }
	// Integer widening keeps every finite float value normal in double, independent of caller DAZ.
	const auto Exponent = (Bits >> 23) & 255; const auto Fraction = Bits & 0x7fffff;
	const double Magnitude = std::ldexp(static_cast<double>(Exponent ? Fraction | 0x800000 : Fraction), Exponent ? static_cast<int>(Exponent) - 150 : -149);
	return (Bits & 0x80000000) ? -Magnitude : Magnitude;
}
}
