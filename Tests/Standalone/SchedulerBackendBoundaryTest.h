#pragma once

#include "Scheduler/Data/SchedulerTypes.h"

namespace Nexus::Scheduler
{
struct FSchedulerConfig;
struct FSchedulerTickInput;
}

namespace Nexus::Scheduler::Tests
{
struct FSchedulerBenchmarkOptions;

class FSchedulerBackendBoundaryTest final
{
public:
	[[nodiscard]] static bool Run(const FSchedulerBenchmarkOptions& Options);

private:
	static constexpr FSchedulerCount OrderRequestCount = 65;
	static constexpr FSchedulerCount RankRequestCount = 320;
	[[nodiscard]] static bool RunBudgetBoundary(const FSchedulerBenchmarkOptions& Options);
	[[nodiscard]] static bool RunWorkOrder(const FSchedulerBenchmarkOptions& Options, FSchedulerWorkId IdGap);
	[[nodiscard]] static bool RunCanonicalRanking(
		const FSchedulerBenchmarkOptions& Options, FSchedulerWorkId IdGap, bool bHasRankVariation);
	[[nodiscard]] static bool RunExhaustion(const FSchedulerBenchmarkOptions& Options, bool bHasMidProtectedExhaustion);
	[[nodiscard]] static bool RunScratchReuse(const FSchedulerBenchmarkOptions& Options);
	[[nodiscard]] static bool MatchReference(
		const FSchedulerConfig& Config, const FSchedulerTickInput& Input, bool bNeedsWarmup = false);
};
}
