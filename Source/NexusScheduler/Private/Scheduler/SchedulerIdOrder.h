#pragma once

#include "Scheduler/Data/SchedulerTypes.h"

namespace Nexus::Scheduler
{
struct FSchedulerIdOrder
{
	FSchedulerWorkId WorkId = 0;
	FSchedulerCount InputIndex = 0;
};
}
