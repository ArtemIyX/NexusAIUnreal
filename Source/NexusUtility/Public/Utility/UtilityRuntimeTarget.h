#pragma once

#include "Utility/UtilityFactSnapshot.h"
#include "Utility/UtilityTargetKey.h"

namespace Nexus::Utility
{
struct FUtilityRuntimeTarget
{
	FUtilityTargetKey Key;
	FUtilityTick ValidThrough = 0;
	bool bHasValidFacts = true;
	FUtilityFactSnapshot Facts;
};
}
