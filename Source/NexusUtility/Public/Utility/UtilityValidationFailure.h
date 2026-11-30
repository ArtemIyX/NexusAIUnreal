#pragma once

#include "Utility/UtilityTypes.h"
#include "Utility/UtilityValidationReason.h"

#include <optional>

namespace NexusUtility
{
struct FUtilityValidationFailure
{
	EUtilityValidationReason Reason;
	std::optional<FUtilityIndex> Index; // Bucket or candidate index, according to the reason.
	std::optional<FUtilityIndex> ConsiderationIndex;
	std::optional<FUtilityIndex> CurveSampleIndex;
};
}
