#pragma once

#include "Utility/Data/Structs/UtilityValidationFailure.h"

namespace Nexus::Utility
{
struct FUtilityRequest;

struct FUtilityPreparationCounts
{
	[[nodiscard]] std::optional<FUtilityValidationFailure> Measure(const FUtilityRequest& Request) noexcept;

	FUtilityIndex Values = 0;
	FUtilityIndex Curves = 0;
	FUtilityIndex Samples = 0;
};
}
