#pragma once

#include "Scheduler/Data/Structs/FSchedulerDecision.h"
#include "Scheduler/Data/Structs/FSchedulerSliceSummary.h"
#include "Scheduler/Data/Structs/FSchedulerState.h"
#include "Scheduler/Data/Structs/FSchedulerTickResult.h"

#include <vector>

namespace Nexus::Scheduler::Tests
{
struct FSchedulerReferenceObservation
{
	FSchedulerTickResult Result{};
	FSchedulerState State{};
	std::vector<FSchedulerDecision> Decisions;
	std::vector<FSchedulerSliceSummary> Summaries;
};
}
