#pragma once

namespace Nexus::Scheduler::Tests
{
struct FSchedulerBenchmarkOptions;

class FSchedulerBackendBoundaryTest final
{
public:
	[[nodiscard]] static bool Run(const FSchedulerBenchmarkOptions& Options);
};
}
