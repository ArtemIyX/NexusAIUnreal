#pragma once

#include <cstdint>

namespace Nexus::Hearing::Tests
{
struct FHearingEvaluationStats
{
	std::uint64_t CategoryLookups = 0;
	std::uint64_t TerrainLookups = 0;
	std::uint64_t Evaluated = 0;
	std::uint64_t Produced = 0;
	std::uint64_t Certified = 0;
	std::uint64_t Blocked = 0;
	std::uint64_t Missing = 0;
	std::uint64_t Fallback = 0;
	std::uint64_t Invalid = 0;
};
}
