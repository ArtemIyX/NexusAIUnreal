#pragma once

#include "Hfsm/Data/Structs/HfsmLimits.h"

namespace Nexus::HFSM
{
struct FHfsmPreparationLimits
{
	static constexpr std::size_t DefaultPreparedBytes = 64 * 1024 * 1024;
	static constexpr std::size_t DefaultColdPeakBytes = 80 * 1024 * 1024;

	std::size_t MaxStates = FHfsmLimits::InvalidId;
	std::size_t MaxBindings = FHfsmLimits::InvalidId;
	std::size_t MaxTasks = FHfsmLimits::InvalidId;
	std::size_t MaxGuards = FHfsmLimits::InvalidId;
	std::size_t MaxTransitions = FHfsmLimits::InvalidId;
	std::size_t MaxPreparedBytes = DefaultPreparedBytes;
	std::size_t MaxColdPeakBytes = DefaultColdPeakBytes;
};
struct FHfsmPreparationCapacity
{
	// Retained bytes include the facade once. Cold peak counts candidate heap only.
	std::size_t ReservedBytes = 0;
	std::size_t ColdScratchBytes = 0;
	std::size_t ColdPeakBytes = 0;
	std::size_t AllocationCount = 0;
};
}
