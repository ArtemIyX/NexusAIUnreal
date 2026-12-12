#pragma once

#include <cstddef>

namespace Nexus::Scheduler
{
struct FSchedulerPreparation
{
	std::size_t ReservedBytes = 0;
	std::size_t AllocationCount = 0;
};
}
