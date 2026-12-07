#pragma once

#include "Scheduler/Data/Structs/FSchedulerOptionalPolicy.h"
#include "Scheduler/Data/SchedulerTypes.h"
#include <vector>

namespace Nexus::Scheduler
{
struct FSchedulerSliceDefinition
{
	FSchedulerSliceId SliceId = 0;
	FSchedulerTick BasePeriodTicks = 1;
	bool bIsProtected = false;
	std::vector<FSchedulerOptionalPolicy> OptionalPolicies;
};
}
