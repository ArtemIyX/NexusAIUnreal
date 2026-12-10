#pragma once

#include <cstdint>

namespace Nexus::Hearing::Tests
{
struct FHearingQueryStats
{
	std::uint64_t CategoryLookups = 0;
	std::uint64_t UnknownSounds = 0;
	std::uint64_t InvalidPairs = 0;
	std::uint64_t BucketsChecked = 0;
	std::uint64_t BucketsCulled = 0;
	std::uint64_t ExactRangeChecks = 0;
	std::uint64_t RangeBatchCalls = 0;
	std::uint64_t NativeRangePositions = 0;
	std::uint64_t OutOfRangePairs = 0;
	std::uint64_t EligiblePairs = 0;
	std::uint64_t BudgetRejectedPairs = 0;
};
}
