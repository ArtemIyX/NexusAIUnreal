#pragma once

#include "Scheduler/Data/SchedulerTypes.h"

namespace Nexus::Scheduler
{
struct FSchedulerCadenceParams
{
	FSchedulerTick Period = 1;
	FSchedulerTick Remainder = 0;
	FSchedulerTick Mask = 0;
	bool bIsPowerOfTwo = true;
};
}
