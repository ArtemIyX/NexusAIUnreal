#pragma once

#include "Scheduler/Data/Structs/FSchedulerDecision.h"
#include "Scheduler/Data/Structs/FSchedulerSliceSummary.h"

#include <span>

namespace Nexus::Scheduler
{
struct FSchedulerTickOutput
{
	std::span<FSchedulerDecision> Decisions;
	std::span<FSchedulerSliceSummary> SliceSummaries;
};
}
