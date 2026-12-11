#include "Utility/Profile/UtilityProfileFact.h"

#include <cmath>
#include <limits>

namespace Nexus::Utility
{
bool FUtilityProfileFact::Accepts(double Value) const noexcept
{
	return Value >= Minimum && Value <= Maximum && FitsType(Type, Value);
}

bool FUtilityProfileFact::FitsType(EUtilityFactType Type, double Value) noexcept
{
	if (!std::isfinite(Value))
	{
		return false;
	}
	switch (Type)
	{
	case EUtilityFactType::Bool:
		return Value == 0.0 || Value == 1.0;
	case EUtilityFactType::Int32:
		return Value >= std::numeric_limits<std::int32_t>::min() && Value <= std::numeric_limits<std::int32_t>::max()
			&& std::trunc(Value) == Value;
	case EUtilityFactType::Float32:
		return std::abs(Value) <= std::numeric_limits<float>::max();
	}
	return false;
}
}
