#pragma once

#if WITH_DEV_AUTOMATION_TESTS
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialWorldAutomationTiming
{
	std::uint64_t TickCycles = 0;
	std::uint64_t CoverPrepareCycles = 0;
	std::uint64_t CoverBeginCycles = 0;
	std::uint64_t CoverAdvanceCycles = 0;
	std::uint32_t CoverPrepares = 0;
	std::uint32_t CoverBegins = 0;
	std::uint32_t CoverAdvances = 0;
};
}
#endif
