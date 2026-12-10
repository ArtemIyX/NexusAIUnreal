#pragma once

#include "HearingBenchmarkClock.h"

#include <cstddef>

namespace Nexus::Hearing::Tests
{
struct FHearingBenchmarkRelease
{
	std::size_t Begin = 0;
	std::size_t End = 0;
	FHearingBenchmarkClock::FTick Tick = 0;
	FHearingTimeUs Time = 0;
};
}
