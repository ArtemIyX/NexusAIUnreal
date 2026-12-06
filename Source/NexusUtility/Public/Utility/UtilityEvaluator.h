#pragma once

#include "Utility/Data/Structs/UtilityRequest.h"
#include "Utility/Data/Structs/UtilityResult.h"

namespace Nexus::Utility
{
class NEXUSUTILITY_API FUtilityEvaluator
{
public:
	// The evaluator keeps no state between calls and leaves diagnostics untouched on invalid requests.
	[[nodiscard]] static FUtilityResult Evaluate(const FUtilityRequest& Request);
};
}
