#pragma once

#include "Scheduler/Data/Structs/FSchedulerOptionalPolicy.h"
#include "Scheduler/Data/SchedulerTypes.h"
#include <span>

namespace Nexus::Scheduler
{
struct FSchedulerSliceView
{
	FSchedulerSliceId SliceId = 0;
	FSchedulerTick BasePeriodTicks = 1;
	bool bIsProtected = false;
	std::span<const FSchedulerOptionalPolicy> OptionalPolicies;
};
}
