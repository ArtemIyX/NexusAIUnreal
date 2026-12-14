#pragma once

#include "Hearing/Data/HearingTypes.h"

namespace Nexus::Hearing::Tests
{
class FHearingBenchmarkClock
{
public:
	using FTick = std::uint64_t;
	static constexpr FTick TicksPerSecond = 60;
	static constexpr FHearingTimeUs UsPerSecond = 1'000'000;

	// Tick n occurs at floor(n * 1,000,000 / 60) µs. Find the first
	// representable tick at or after the requested time without FP.
	[[nodiscard]] static FTick FirstAtOrAfter(FHearingTimeUs Time) noexcept;
	[[nodiscard]] static bool TryGetTime(FTick Tick, FHearingTimeUs& Time) noexcept;
	[[nodiscard]] static bool CheckBoundaries() noexcept;
};
}
