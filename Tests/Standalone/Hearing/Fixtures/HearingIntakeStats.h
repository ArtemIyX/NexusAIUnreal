#pragma once

#include <cstddef>

namespace Nexus::Hearing::Tests
{
struct FHearingIntakeStats
{
	std::size_t Rows = 0;
	std::size_t Supported = 0;
	std::size_t Filtered = 0;
	std::size_t CapacityDropped = 0;
};
}
