#pragma once

#include "Utility/Prepared/UtilityEvaluationTiming.h"
#include "Utility/Prepared/UtilityPreparedInput.h"

namespace NexusUtility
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
