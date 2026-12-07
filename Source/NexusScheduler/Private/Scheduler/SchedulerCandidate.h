#pragma once

#include "Scheduler/Data/SchedulerTypes.h"

#include <cstddef>
#include <cstdint>
#include <limits>

namespace Nexus::Scheduler
{
struct FSchedulerCandidate
{
	static constexpr std::uint32_t ProtectedGroup = 0;
	static constexpr std::uint32_t AgedGroup = 1;
	static constexpr std::uint32_t RegularGroup = 2;
	static constexpr std::size_t GroupCount = 3;
	static constexpr unsigned PriorityBits = std::numeric_limits<std::uint32_t>::digits;
	static constexpr unsigned GroupShift = PriorityBits + std::numeric_limits<std::uint8_t>::digits;
	static constexpr std::uint64_t ClassPriorityMask = (1ULL << GroupShift) - 1;

	FSchedulerWorkId WorkId = 0;
	FSchedulerTick AgedSince = 0;
	std::uint64_t PackedRank = static_cast<std::uint64_t>(RegularGroup) << GroupShift;
	FSchedulerCount InputIndex = 0;
	FSchedulerCount DecisionIndex = 0;

	[[nodiscard]] std::uint32_t ReadGroup() const noexcept
	{
		return static_cast<std::uint32_t>(PackedRank >> GroupShift);
	}
	[[nodiscard]] std::uint64_t ReadClassPriority() const noexcept { return PackedRank & ClassPriorityMask; }
};

static_assert(
	sizeof(FSchedulerCandidate)
	== sizeof(FSchedulerWorkId) + sizeof(FSchedulerTick) + sizeof(std::uint64_t) + 2 * sizeof(FSchedulerCount));
}
