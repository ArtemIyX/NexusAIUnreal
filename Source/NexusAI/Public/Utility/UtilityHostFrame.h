#pragma once

#include "Utility/UtilityTypes.h"

namespace Nexus::Utility
{
struct FUtilityHostFrame
{
	FUtilityTick Tick = 0;
	std::uint32_t Requests = 0;
	std::uint32_t Runs = 0;
	std::uint32_t Deferred = 0;
	std::uint32_t Waits = 0;
	std::uint32_t Evaluated = 0;
	std::uint32_t Candidates = 0;
	std::uint64_t EvaluatorCycles = 0;
	std::uint64_t DecisionCycles = 0;
};
}
