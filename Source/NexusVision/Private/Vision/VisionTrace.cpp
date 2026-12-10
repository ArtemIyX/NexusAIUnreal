#include "VisionTrace.h"

namespace Nexus::Vision
{
FVisionTimer::FVisionTimer(std::uint64_t* const InOutput) noexcept
	: Output(InOutput)
{
	if (Output != nullptr)
	{
		Start = FClock::now();
	}
}

FVisionTimer::~FVisionTimer()
{
	if (Output != nullptr)
	{
		const std::chrono::nanoseconds Elapsed =
			std::chrono::duration_cast<std::chrono::nanoseconds>(FClock::now() - Start);
		*Output += static_cast<std::uint64_t>(Elapsed.count());
	}
}

std::uint64_t* FVisionTimer::Field(FVisionTiming* const Timing, std::uint64_t FVisionTiming::* const Member) noexcept
{
	return Timing != nullptr ? &(Timing->*Member) : nullptr;
}
}
