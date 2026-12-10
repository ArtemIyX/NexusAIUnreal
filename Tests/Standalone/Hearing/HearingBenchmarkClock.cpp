#include "HearingBenchmarkClock.h"

#include <limits>

namespace Nexus::Hearing::Tests
{
FHearingBenchmarkClock::FTick FHearingBenchmarkClock::FirstAtOrAfter(const FHearingTimeUs Time) noexcept
{
	const FTick Whole = Time / UsPerSecond * TicksPerSecond;
	const FTick Remainder = (Time % UsPerSecond * TicksPerSecond + UsPerSecond - 1U) / UsPerSecond;
	return Whole + Remainder;
}

bool FHearingBenchmarkClock::TryGetTime(const FTick Tick, FHearingTimeUs& Time) noexcept
{
	constexpr FHearingTimeUs MaxTime = (std::numeric_limits<FHearingTimeUs>::max)();
	const FHearingTimeUs Seconds = Tick / TicksPerSecond;
	const FHearingTimeUs Fraction = Tick % TicksPerSecond * UsPerSecond / TicksPerSecond;
	if (Seconds > (MaxTime - Fraction) / UsPerSecond)
	{
		return false;
	}
	Time = Seconds * UsPerSecond + Fraction;
	return true;
}

bool FHearingBenchmarkClock::CheckBoundaries() noexcept
{
	FHearingTimeUs Third = 0;
	return FirstAtOrAfter(0) == 0 && FirstAtOrAfter(16'666) == 1 && FirstAtOrAfter(16'667) == 2
		&& FirstAtOrAfter(33'333) == 2 && FirstAtOrAfter(33'334) == 3 && FirstAtOrAfter(50'000) == 3
		&& FirstAtOrAfter(50'001) == 4 && TryGetTime(3, Third) && Third == 50'000
		&& !TryGetTime(FirstAtOrAfter((std::numeric_limits<FHearingTimeUs>::max)()), Third);
}
} // namespace Nexus::Hearing::Tests
