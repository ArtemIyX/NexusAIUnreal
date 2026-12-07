#pragma once

#include "Scheduler/Data/Structs/FSchedulerTickInput.h"

#include <array>
#include <optional>
#include <vector>

namespace Nexus::Scheduler::Tests
{
struct FSchedulerBenchmarkTick
{
	static constexpr FSchedulerCount SliceCount = 4;
	using FSliceBudgets = std::array<FSchedulerSliceBudget, SliceCount>;

	FSchedulerTick Tick = 0;
	std::vector<FSchedulerRequest> Requests;
	FSchedulerBudgetUnits GlobalCapacity = 0;
	FSliceBudgets SliceBudgets{};
	std::optional<FSchedulerPressure> Pressure{};

	[[nodiscard]] FSchedulerTickInput ReadInput() const noexcept
	{
		return {Tick, Requests, {GlobalCapacity, SliceBudgets}, Pressure};
	}
};
}
