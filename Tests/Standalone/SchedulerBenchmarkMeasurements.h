#pragma once

#include "SchedulerBenchmarkStats.h"
#include "SchedulerBenchmarkTick.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"

#include <array>
#include <vector>

namespace Nexus::Scheduler::Tests
{
struct FSchedulerBenchmarkMeasurements
{
	std::vector<double> Microseconds;
	std::vector<FSchedulerDecision> Decisions;
	std::array<FSchedulerSliceSummary, FSchedulerBenchmarkTick::SliceCount> Summaries{};
	FSchedulerBenchmarkStats Expected{};

	[[nodiscard]] FSchedulerTickOutput ReadOutput() noexcept { return {Decisions, Summaries}; }
};
}
