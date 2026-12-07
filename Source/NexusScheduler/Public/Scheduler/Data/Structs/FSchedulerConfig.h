#pragma once

#include "Scheduler/Data/Structs/FSchedulerDegradationConfig.h"
#include "Scheduler/Data/Structs/FSchedulerSliceDefinition.h"
#include "Scheduler/Data/SchedulerTypes.h"
#include <span>

namespace Nexus::Scheduler
{
struct FSchedulerConfig
{
	static constexpr FSchedulerTick DefaultAgingWaitTicks = 30;

	std::span<const FSchedulerSliceDefinition> Slices;
	FSchedulerCount MaxRequests = 0;
	FSchedulerTick AgingWaitTicks = DefaultAgingWaitTicks;
	FSchedulerDegradationConfig Degradation{};
};
}
