#pragma once

#include "SchedulerCandidate.h"
#include "SchedulerIdOrder.h"
#include "SchedulerSliceTick.h"
#include "Scheduler/Data/Structs/FSchedulerDecision.h"
#include "Scheduler/Data/Structs/FSchedulerSliceSummary.h"
#include "Scheduler/Data/Structs/FSchedulerTickResult.h"

#include <cstdint>
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Scheduler
{
struct FSchedulerTickPlan
{
	void Reset() noexcept;

	RuntimeSupport::FBuffer<FSchedulerCandidate> Candidates;
	RuntimeSupport::FBuffer<FSchedulerCandidate> RankScratch;
	RuntimeSupport::FBuffer<FSchedulerIdOrder> WorkOrder;
	RuntimeSupport::FBuffer<FSchedulerIdOrder> IdSortScratch;
	// One-based indices allow zero to mark an unused ID slot while building the dense order.
	RuntimeSupport::FBuffer<FSchedulerCount> DenseWorkOrder;
	RuntimeSupport::FBuffer<std::uint16_t> RequestSlices;
	RuntimeSupport::FBuffer<FSchedulerSliceTick> SliceFacts;
	RuntimeSupport::FBuffer<FSchedulerDecision> Decisions;
	RuntimeSupport::FBuffer<FSchedulerSliceSummary> SliceSummaries;
	FSchedulerTickResult Result{};
	FSchedulerTick Tick = 0;
	FSchedulerBudgetUnits GlobalCapacity = 0;
	bool bAreDecisionsCanonical = false;
};
}
