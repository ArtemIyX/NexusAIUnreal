#pragma once

#include "Utility/UtilityTypes.h"

namespace Nexus::Utility
{
struct FUtilityPreparedConsideration
{
	FUtilityScore Minimum = 0.0;
	FUtilityScore RangeFactor = 1.0;
	FUtilityIndex FirstSample = 0;
	FUtilityIndex SampleCount = 0;
	bool bUsesExactReciprocal = true;
};
}
