#pragma once

#include <array>
#include <cstdint>

namespace Nexus::Scheduler
{
using FSchedulerLaneValues = std::array<std::uint64_t, 8>;
using FSchedulerLaneMask = unsigned;
}
