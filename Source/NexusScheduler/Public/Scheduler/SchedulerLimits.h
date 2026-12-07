#pragma once

#include "Scheduler/Data/SchedulerTypes.h"
#include <limits>

namespace Nexus::Scheduler
{
class FSchedulerLimits final
{
public:
	static constexpr FSchedulerCount MaxRequests = 65'536;
	static constexpr FSchedulerCount MaxSlices = 256;
	static constexpr FSchedulerLevel MaxLevels = 16;
	static constexpr FSchedulerCount InvalidRunOrdinal = (std::numeric_limits<FSchedulerCount>::max)();
};
}
