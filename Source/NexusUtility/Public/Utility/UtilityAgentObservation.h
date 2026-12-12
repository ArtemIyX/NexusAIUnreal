#pragma once

#include "Utility/UtilityAgentChoice.h"

namespace Nexus::Utility
{
struct FUtilityAgentObservation
{
	FUtilityAgentChoice Choice;
	FUtilityAgentChoice LastEnter;
	FUtilityAgentChoice LastExit;
	std::uint64_t EnterCount = 0;
	std::uint64_t ExitCount = 0;
	std::uint64_t EvaluationCount = 0;
	FUtilityTick LastEvaluation = 0;
	FUtilityTick FirstEligible = 0;
	FUtilityTick LastWakeDelay = 0;
	bool bLastEvaluationWoke = false;
};
}
