#pragma once

#include "Scheduler/Data/Structs/FSchedulerDecision.h"
#include "Scheduler/Data/Structs/FSchedulerSliceSummary.h"
#include "Scheduler/Data/Structs/FSchedulerState.h"
#include "Scheduler/Data/Structs/FSchedulerTickResult.h"

#include <map>

namespace Nexus::Scheduler::Tests
{
struct FSchedulerReferencePlan
{
	FSchedulerTickResult Result{};
	FSchedulerState State{};
	std::map<FSchedulerWorkId, FSchedulerDecision> Decisions;
	std::map<FSchedulerSliceId, FSchedulerSliceSummary> Summaries;
};
}
