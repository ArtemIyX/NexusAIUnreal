#pragma once

#include "Foliage/GridTransmittancePort.h"
#include "FoliageBenchmarkClock.h"

namespace Nexus::Foliage::Tests
{
class FFoliageBenchmarkMedia final : public ITransmittancePort
{
public:
	[[nodiscard]] ETransmittanceSubmitStatus Submit(
		const FFoliageSequence Ticket, const std::span<const FTransmittanceQuery> Queries) noexcept override
	{
		const FFoliageBenchmarkClock::FClock::time_point Start = FFoliageBenchmarkClock::FClock::now();
		const ETransmittanceSubmitStatus Result = Grid.Submit(Ticket, Queries);
		Nanoseconds += FFoliageBenchmarkClock::Elapsed(Start);
		return Result;
	}

	[[nodiscard]] FTransmittancePoll Poll(
		const FFoliageSequence Ticket, const std::span<FTransmittanceResult> Results) noexcept override
	{
		const FFoliageBenchmarkClock::FClock::time_point Start = FFoliageBenchmarkClock::FClock::now();
		const FTransmittancePoll Result = Grid.Poll(Ticket, Results);
		Nanoseconds += FFoliageBenchmarkClock::Elapsed(Start);
		return Result;
	}

	void RequestCancel(const FFoliageSequence Ticket) noexcept override { Grid.RequestCancel(Ticket); }

	FGridTransmittancePort Grid;
	std::uint64_t Nanoseconds = 0;
};
}
