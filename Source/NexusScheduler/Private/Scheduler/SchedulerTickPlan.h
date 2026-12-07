#pragma once

#include "SchedulerCandidate.h"
#include "Scheduler/Data/Structs/FSchedulerDecision.h"
#include "Scheduler/Data/Structs/FSchedulerSliceSummary.h"
#include "Scheduler/Data/Structs/FSchedulerTickResult.h"

#include <vector>

namespace Nexus::Scheduler
{
struct FSchedulerTickPlan
{
	std::vector<FSchedulerCandidate> Candidates;
	std::vector<FSchedulerDecision> Decisions;
	std::vector<FSchedulerSliceSummary> SliceSummaries;
	FSchedulerTickResult Result{};
};
}
