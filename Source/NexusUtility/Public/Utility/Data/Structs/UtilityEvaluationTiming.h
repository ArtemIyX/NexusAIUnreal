#pragma once

#include "Utility/UtilityTypes.h"

namespace NexusUtility
{
struct FUtilityEvaluationTiming
{
	FUtilityTick Now = 0;
	bool bIsStable = false;
	bool bHasWakeEvent = false;
};
}
