#pragma once

#include "Utility/UtilityTypes.h"

#include <span>

namespace Nexus::Utility
{
struct FUtilityConsideration
{
	FUtilityValue Value = 0.0F;
	FUtilityValue Min = 0.0F;
	FUtilityValue Max = 1.0F;

	// Uniformly spaced samples on [0, 1]. An empty view uses the identity curve.
	std::span<const FUtilityValue> CurveSamples;
};
}
