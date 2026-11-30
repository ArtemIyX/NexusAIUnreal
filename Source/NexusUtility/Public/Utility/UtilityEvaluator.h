#pragma once

#include "Utility/UtilityRequest.h"
#include "Utility/UtilityResult.h"

namespace NexusUtility
{
class NEXUSUTILITY_API FUtilityEvaluator
{
public:
	// The evaluator keeps no state between calls and leaves diagnostics untouched on invalid requests.
	[[nodiscard]] static FUtilityResult Evaluate(const FUtilityRequest& Request);
};
}
