#pragma once

#include "Attention/Data/Structs/AttentionCurvePoint.h"

#include <array>
#include <cstddef>

namespace Nexus::Attention
{
// Endpoints clamp. Active points have strictly increasing inputs and unit factors.
struct FAttentionCurve
{
	static constexpr std::size_t MaxPoints = 8;
	std::array<FAttentionCurvePoint, MaxPoints> Points{};
	std::size_t Count = 0;
	double MissingFactor = 1.0;
};
}
