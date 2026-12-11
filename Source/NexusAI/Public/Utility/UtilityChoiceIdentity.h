#pragma once

#include "Utility/UtilityTargetKey.h"

namespace Nexus::Utility
{
struct FUtilityChoiceIdentity
{
	FUtilityOptionId Option = 0;
	FUtilityTargetKey Target;
	[[nodiscard]] bool operator==(const FUtilityChoiceIdentity&) const = default;
};
}
