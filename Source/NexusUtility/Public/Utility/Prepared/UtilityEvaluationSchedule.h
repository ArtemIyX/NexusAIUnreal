#pragma once

#include "Utility/Data/Structs/UtilityEvaluationTiming.h"

namespace Nexus::Utility
{
class NEXUSUTILITY_API FUtilityEvaluationSchedule
{
public:
	// Use a stable ordinal to distribute the first stable evaluation within the interval.
	FUtilityEvaluationSchedule(FUtilityTick StartTick, FUtilityTick StableInterval, FUtilityTick AgentOrdinal);

	[[nodiscard]] bool IsDue(const FUtilityEvaluationTiming& Timing) const;
	void RecordEvaluation(FUtilityTick Now);

private:
	FUtilityTick StableInterval;
	FUtilityTick LastTick;
	FUtilityTick NextTick;
	bool bHasEvaluated = false;
};
}
