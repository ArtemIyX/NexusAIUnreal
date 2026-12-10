#pragma once

#include "Vision/Data/Structs/VisionTiming.h"
#include <chrono>

namespace Nexus::Vision
{
class FVisionTimer
{
public:
	explicit FVisionTimer(std::uint64_t* Output) noexcept;
	~FVisionTimer();
	FVisionTimer(const FVisionTimer&) = delete;
	FVisionTimer& operator=(const FVisionTimer&) = delete;

	[[nodiscard]] static std::uint64_t* Field(FVisionTiming* Timing, std::uint64_t FVisionTiming::* Member) noexcept;

private:
	using FClock = std::chrono::steady_clock;
	std::uint64_t* Output;
	FClock::time_point Start{};
};
}

#if defined(NEXUSVISION_INSIGHTS) && NEXUSVISION_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUS_VISION_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUS_VISION_SCOPE(Name)
#endif
