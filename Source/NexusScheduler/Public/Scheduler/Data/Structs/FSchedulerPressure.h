#pragma once

#include <cstdint>

namespace Nexus::Scheduler
{
struct FSchedulerPressure
{
	std::uint32_t ProjectedDemand = 0;
	std::uint32_t Capacity = 0;
};
}
