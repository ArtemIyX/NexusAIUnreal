#pragma once

#include "Scheduler/Data/Enums/ESchedulerBackend.h"
#include "Scheduler/Data/Structs/FSchedulerDegradationConfig.h"
#include "Scheduler/Data/Structs/FSchedulerSliceView.h"
#include <cstddef>
#include <limits>
#include <span>

namespace Nexus::Scheduler
{
struct FSchedulerConfigView
{
	std::span<const FSchedulerSliceView> Slices;
	FSchedulerCount MaxRequests = 0;
	FSchedulerTick AgingWaitTicks = 30;
	FSchedulerDegradationConfig Degradation{};
	ESchedulerBackend Backend = ESchedulerBackend::Auto;
	bool bUseSimdIdSort = false;
	bool bUseSimdCandidateSort = false;
	bool bUseSimdFilters = true;
	std::size_t MaxReservedBytes = (std::numeric_limits<std::size_t>::max)();
};
}
