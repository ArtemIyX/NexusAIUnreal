#pragma once

#include "Utility/UtilityTypes.h"

namespace Nexus::Utility
{
struct FUtilityEvaluationTiming
{
	FUtilityTick Now = 0;
	bool bIsStable = false;
	bool bHasWakeEvent = false;
};
}
