#pragma once

#include <cstddef>

namespace Nexus::HTN
{
struct FHtnPreparationLimits
{
	std::size_t MaxPreparedBytes = 64 * 1024 * 1024;
	std::size_t MaxColdPeakBytes = 80 * 1024 * 1024;
	bool bEnablePackedGuards = true;
};

// Includes one facade and maximum selected retained payload; actual optional storage may be smaller.
struct FHtnPreparationCapacity
{
	std::size_t ReservedBytes = 0;
	std::size_t ColdScratchBytes = 0;
	// Candidate heap only, excluding the existing facade, old state, caller input and allocator bookkeeping.
	std::size_t ColdPeakBytes = 0;
	std::size_t AllocationCount = 0;
};
} // namespace Nexus::HTN
