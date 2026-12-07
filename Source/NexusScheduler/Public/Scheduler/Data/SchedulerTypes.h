#pragma once

#include <cstdint>

namespace Nexus::Scheduler
{
using FSchedulerWorkId = std::uint64_t;
using FSchedulerOwnerId = std::uint64_t;
using FSchedulerSliceId = std::uint32_t;
using FSchedulerTick = std::uint64_t;
using FSchedulerPriority = std::int32_t;
using FSchedulerBudgetUnits = std::uint32_t;
using FSchedulerCount = std::uint32_t;
using FSchedulerLevel = std::uint8_t;
}
