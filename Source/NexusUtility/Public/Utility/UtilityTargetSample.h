#pragma once

#include "Utility/UtilityFactSample.h"
#include "Utility/UtilityTargetKey.h"
#include <span>

namespace Nexus::Utility
{
struct FUtilityTargetSample
{
	FUtilityTargetKey Key;
	FUtilityTick ValidThrough = 0;
	FUtilityValue Priority = 0.0F;
	std::span<const FUtilityFactSample> Facts;
};
}
