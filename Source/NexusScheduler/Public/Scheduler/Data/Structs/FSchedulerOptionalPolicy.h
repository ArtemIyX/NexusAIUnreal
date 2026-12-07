#pragma once

#include "Scheduler/Data/SchedulerTypes.h"

namespace Nexus::Scheduler
{
struct FSchedulerOptionalPolicy
{
	bool bIsEnabled = true;
	FSchedulerTick PeriodTicks = 1;
};
}
