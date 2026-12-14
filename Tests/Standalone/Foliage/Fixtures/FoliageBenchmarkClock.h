#pragma once

#include <chrono>
#include <cstdint>

namespace Nexus::Foliage::Tests
{
class FFoliageBenchmarkClock
{
public:
	using FClock = std::chrono::steady_clock;

	[[nodiscard]] static std::uint64_t Elapsed(const FClock::time_point Start) noexcept
	{
		return static_cast<std::uint64_t>(
			std::chrono::duration_cast<std::chrono::nanoseconds>(FClock::now() - Start).count());
	}
};
}
