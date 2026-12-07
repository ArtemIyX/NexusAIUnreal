#pragma once

#include "Scheduler/Data/SchedulerTypes.h"

namespace Nexus::Scheduler
{
struct FSchedulerSliceBudget
{
	FSchedulerSliceId SliceId = 0;
	FSchedulerBudgetUnits Capacity = 0;
};
}
