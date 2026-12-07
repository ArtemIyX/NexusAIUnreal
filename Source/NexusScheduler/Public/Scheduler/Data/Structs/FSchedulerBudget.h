#pragma once

#include "Scheduler/Data/Structs/FSchedulerSliceBudget.h"
#include "Scheduler/Data/SchedulerTypes.h"
#include <span>

namespace Nexus::Scheduler
{
struct FSchedulerBudget
{
	FSchedulerBudgetUnits GlobalCapacity = 0;
	std::span<const FSchedulerSliceBudget> SliceBudgets;
};
}
