#pragma once

#include <cstddef>

namespace Nexus::Hearing::Tests
{
struct FHearingArrivalStats
{
	std::size_t Released = 0;
	std::size_t Stale = 0;
};
}
