#pragma once

#include "Utility/Data/Structs/UtilityEvaluationTiming.h"
#include "Utility/Data/Structs/UtilityPreparedInput.h"

namespace Nexus::Utility
{
class FUtilityEvaluationSchedule;

struct FUtilityScheduledInput
{
	FUtilityPreparedInput Input;
	FUtilityEvaluationTiming Timing;
	// Use a distinct schedule per agent. A null schedule evaluates immediately.
	FUtilityEvaluationSchedule* Schedule = nullptr;
};
}
