#pragma once

#include <cstddef>
#include <cstdint>

namespace Nexus::Hearing::Tests
{
struct FHearingBenchmarkReceptionCounts
{
	std::uint64_t QueuePushes = 0;
	std::uint64_t QueuePushed = 0;
	std::uint64_t Releases = 0;
	std::uint64_t Ready = 0;
	std::uint64_t Stale = 0;
	std::uint64_t QueueOverflows = 0;
	std::uint64_t Heard = 0;
	std::uint64_t Masked = 0;
	std::uint64_t EnvironmentFallback = 0;
	std::uint64_t InvalidPropagation = 0;
	std::uint64_t NotArrived = 0;
	std::uint64_t InvalidSnapshot = 0;
	std::uint64_t MissingEnvironment = 0;
	std::uint64_t HeardComparisons = 0;
	std::uint64_t HeardDisagreements = 0;
	std::uint64_t Checksum = 0;
	std::size_t PeakDepth = 0;
};
}
