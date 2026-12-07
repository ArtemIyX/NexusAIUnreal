#pragma once

#include "Scheduler/Data/SchedulerTypes.h"

#include <cstdint>

namespace Nexus::Scheduler
{
struct FSchedulerCandidate
{
	static constexpr std::uint32_t ProtectedGroup = 0;
	static constexpr std::uint32_t AgedGroup = 1;
	static constexpr std::uint32_t RegularGroup = 2;

	FSchedulerWorkId WorkId = 0;
	FSchedulerTick AgedSince = 0;
	std::uint64_t ClassPriority = 0;
	FSchedulerCount InputIndex = 0;
	std::uint32_t Group = RegularGroup;
};
}
