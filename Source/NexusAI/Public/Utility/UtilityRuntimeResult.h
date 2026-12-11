#pragma once

#include "Utility/Data/Structs/UtilityResult.h"
#include "Utility/UtilityTargetKey.h"

namespace Nexus::Utility
{
struct FUtilityRuntimeResult
{
	FUtilityResult Evaluation;
	FUtilityTargetKey Target;
};
}
