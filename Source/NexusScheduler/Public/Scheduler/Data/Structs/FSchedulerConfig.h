#pragma once

#include "Scheduler/Data/Enums/ESchedulerBackend.h"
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
	// Zero ages any due request carrying a backlog timestamp.
	FSchedulerTick AgingWaitTicks = DefaultAgingWaitTicks;
	FSchedulerDegradationConfig Degradation{};
	ESchedulerBackend Backend = ESchedulerBackend::Auto;
	// Explicit sort experiments use the selected SIMD backend when available.
	bool bUseSimdIdSort = false;
	bool bUseSimdCandidateSort = false;
	// Forced AVX profiles may disable the masks to measure just the sorting stages. Auto uses scalar filters.
	bool bUseSimdFilters = true;
};
}
