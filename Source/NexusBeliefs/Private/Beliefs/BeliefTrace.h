#pragma once

#include <chrono>
#include <cstdint>

namespace Nexus::Beliefs
{
class FBeliefTimer final
{
public:
	explicit FBeliefTimer(std::uint64_t* Output) noexcept;
	~FBeliefTimer();
	FBeliefTimer(const FBeliefTimer&) = delete;
	FBeliefTimer& operator=(const FBeliefTimer&) = delete;

	void Stop() noexcept;

private:
	using FClock = std::chrono::steady_clock;
	std::uint64_t* Output;
	FClock::time_point Start{};
};
}

#if defined(NEXUSBELIEFS_INSIGHTS) && NEXUSBELIEFS_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUS_BELIEFS_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUS_BELIEFS_SCOPE(Name)
#endif
