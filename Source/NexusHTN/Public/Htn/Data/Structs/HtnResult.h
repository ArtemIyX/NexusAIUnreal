#pragma once

#include "Htn/Data/Enums/HtnLimitKind.h"
#include "Htn/Data/Enums/HtnStatus.h"
#include "Htn/Data/Structs/HtnSearchStats.h"
#include "Htn/HtnTypes.h"
#include <cstddef>

namespace Nexus::HTN
{
struct FHtnResult
{
	EHtnStatus Status = EHtnStatus::NoPlan;
	EHtnLimitKind Limit = EHtnLimitKind::None;
	// Counts describe the written prefixes or, on OutputTooSmall, the required capacities.
	std::size_t StepCount = 0;
	std::size_t TraceCount = 0;
	FHtnFactMask FinalFacts = 0;
	FHtnSearchStats Stats;
};
}
