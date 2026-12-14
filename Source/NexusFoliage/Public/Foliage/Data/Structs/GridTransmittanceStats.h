#pragma once

#include "Foliage/Data/Structs/FoliageWork.h"
#include <cstddef>

namespace Nexus::Foliage
{
struct FGridTransmittanceStats
{
	FFoliageWork Work{};
	std::uint64_t Exact = 0;
	std::uint64_t Fallback = 0;
	std::uint64_t Unavailable = 0;
	std::uint64_t Invalid = 0;
	std::uint64_t BudgetExhausted = 0;
	std::uint64_t Cancelled = 0;
	std::uint64_t RejectedSubmissions = 0;
	std::size_t Outstanding = 0;
	std::size_t PeakRetainedRevisions = 0;
	std::size_t ReservedBytes = 0;
	std::uint64_t ReusedQueries = 0;
};
}
