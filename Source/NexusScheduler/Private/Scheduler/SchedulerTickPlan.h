#pragma once

#include "SchedulerCandidate.h"
#include "SchedulerIdOrder.h"
#include "SchedulerSliceTick.h"
#include "Scheduler/Data/Structs/FSchedulerDecision.h"
#include "Scheduler/Data/Structs/FSchedulerSliceSummary.h"
#include "Scheduler/Data/Structs/FSchedulerTickResult.h"

#include <cstdint>
#include <vector>

namespace Nexus::Scheduler
{
struct FSchedulerTickPlan
{
	void Reset() noexcept;

	std::vector<FSchedulerCandidate> Candidates;
	std::vector<FSchedulerCandidate> RankScratch;
	std::vector<FSchedulerIdOrder> WorkOrder;
	std::vector<FSchedulerIdOrder> IdSortScratch;
	// One-based indices allow zero to mark an unused ID slot while building the dense order.
	std::vector<FSchedulerCount> DenseWorkOrder;
	std::vector<std::uint16_t> RequestSlices;
	std::vector<FSchedulerSliceTick> SliceFacts;
	std::vector<FSchedulerDecision> Decisions;
	std::vector<FSchedulerSliceSummary> SliceSummaries;
	FSchedulerTickResult Result{};
	FSchedulerTick Tick = 0;
	FSchedulerBudgetUnits GlobalCapacity = 0;
	bool bAreDecisionsCanonical = false;
};
}
