#include "AttentionRules.h"

#include <cmath>

namespace Nexus::Attention
{
bool FAttentionRules::IsUnitFactor(const double Value) noexcept
{
	return Value >= 0.0 && Value <= 1.0;
}

bool FAttentionRules::IsNumeric(const double Value) noexcept
{
	return std::abs(Value) <= MaxMagnitude;
}
}
