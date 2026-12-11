#pragma once

#include "Utility/UtilityTypes.h"

#include <span>

namespace Nexus::Utility
{
struct FUtilityPreparedCurveReference
{
	std::span<const FUtilityValue> Samples;
	FUtilityIndex Consideration = 0;
};
}
