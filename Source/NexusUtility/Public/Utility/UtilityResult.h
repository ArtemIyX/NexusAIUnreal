#pragma once

#include "Utility/UtilityResultStatus.h"
#include "Utility/UtilitySelection.h"
#include "Utility/UtilityValidationFailure.h"

#include <optional>

namespace NexusUtility
{
struct FUtilityResult
{
	EUtilityResultStatus Status = EUtilityResultStatus::NoChoice;
	std::optional<FUtilitySelection> Selection;
	std::optional<FUtilityValidationFailure> Failure;
};
}
