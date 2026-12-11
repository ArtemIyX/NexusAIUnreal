#pragma once

#include "FoliageBenchmarkClock.h"
#include "Vision/VisionRayPort.h"

namespace Nexus::Foliage::Tests
{
class FFoliageBenchmarkSolid final : public Vision::IVisionRayPort
{
public:
	explicit FFoliageBenchmarkSolid(Vision::IVisionRayPort& Port) noexcept
		: Port(Port)
	{
	}

	[[nodiscard]] Vision::EVisionSubmitStatus Submit(const Vision::FVisionSequence Ticket,
		const std::span<const Vision::FVisionRayRequest> Requests) noexcept override
	{
		const FFoliageBenchmarkClock::FClock::time_point Start = FFoliageBenchmarkClock::FClock::now();
		const Vision::EVisionSubmitStatus Result = Port.Submit(Ticket, Requests);
		Nanoseconds += FFoliageBenchmarkClock::Elapsed(Start);
		return Result;
	}

	[[nodiscard]] Vision::FVisionPoll Poll(
		const Vision::FVisionSequence Ticket, const std::span<Vision::FVisionRayResult> Results) noexcept override
	{
		const FFoliageBenchmarkClock::FClock::time_point Start = FFoliageBenchmarkClock::FClock::now();
		const Vision::FVisionPoll Result = Port.Poll(Ticket, Results);
		Nanoseconds += FFoliageBenchmarkClock::Elapsed(Start);
		return Result;
	}

	void RequestCancel(const Vision::FVisionSequence Ticket) noexcept override { Port.RequestCancel(Ticket); }
	std::uint64_t Nanoseconds = 0;

private:
	Vision::IVisionRayPort& Port;
};
}
