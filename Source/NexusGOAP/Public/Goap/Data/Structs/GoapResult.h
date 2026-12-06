#pragma once

#include "Goap/Data/Structs/GoapCounters.h"
#include "Goap/Data/Enums/GoapStatus.h"
#include "Goap/GoapTypes.h"
#include "Goap/Data/Enums/GoapValidationReason.h"

#include <cstddef>
#include <limits>

namespace Nexus::GOAP
{
struct FGoapResult
{
	static constexpr std::size_t NoActionIndex = std::numeric_limits<std::size_t>::max();

	EGoapStatus Status = EGoapStatus::NoPlanWithinLimits;
	// Filled when a plan is found, including when output capacity is insufficient.
	std::size_t StepCount = 0;
	FGoapPlanCost TotalCost = 0;
	std::size_t RequiredOutputCapacity = 0;
	EGoapValidationReason ValidationReason = EGoapValidationReason::None;
	std::size_t InvalidActionIndex = NoActionIndex;
	FGoapCounters Counters;
};
}
