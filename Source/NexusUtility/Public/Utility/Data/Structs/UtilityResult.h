#pragma once

#include "Utility/Data/Enums/UtilityResultStatus.h"
#include "Utility/Data/Structs/UtilitySelection.h"
#include "Utility/Data/Structs/UtilityValidationFailure.h"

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
