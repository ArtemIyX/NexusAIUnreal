#pragma once

#include <cstdint>

namespace Nexus::Scheduler::Tests
{
struct FSchedulerBenchmarkStats
{
	static constexpr std::uint64_t HashOffset = 14'695'981'039'346'656'037ULL;

	std::uint64_t Admitted = 0;
	std::uint64_t Deferred = 0;
	std::uint64_t Waiting = 0;
	std::uint64_t Checksum = HashOffset;

	[[nodiscard]] bool operator==(const FSchedulerBenchmarkStats&) const = default;
};
}
