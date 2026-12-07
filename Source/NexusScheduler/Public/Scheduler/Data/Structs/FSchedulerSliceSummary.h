#pragma once

#include "Scheduler/Data/SchedulerTypes.h"

namespace Nexus::Scheduler
{
struct FSchedulerSliceSummary
{
	FSchedulerSliceId SliceId = 0;
	FSchedulerBudgetUnits Capacity = 0;
	FSchedulerBudgetUnits AdmittedCost = 0;

	[[nodiscard]] bool operator==(const FSchedulerSliceSummary&) const = default;
};
}
