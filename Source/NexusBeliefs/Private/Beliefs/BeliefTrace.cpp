#include "BeliefTrace.h"

namespace Nexus::Beliefs
{
FBeliefTimer::FBeliefTimer(std::uint64_t* const InOutput) noexcept
	: Output(InOutput)
{
	if (Output != nullptr)
	{
		Start = FClock::now();
	}
}

FBeliefTimer::~FBeliefTimer()
{
	Stop();
}

void FBeliefTimer::Stop() noexcept
{
	if (Output != nullptr)
	{
		const std::chrono::nanoseconds Delta =
			std::chrono::duration_cast<std::chrono::nanoseconds>(FClock::now() - Start);
		*Output += static_cast<std::uint64_t>(Delta.count());
		Output = nullptr;
	}
}
}
