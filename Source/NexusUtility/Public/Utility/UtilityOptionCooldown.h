#pragma once

#include "Utility/UtilityTypes.h"

namespace Nexus::Utility
{
struct FUtilityOptionCooldown
{
	FUtilityOptionId Option = 0;
	FUtilityTick Until = 0;
};
}
