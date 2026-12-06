#pragma once

#include "Utility/Data/Structs/UtilitySelection.h"

#include <optional>

namespace Nexus::Utility
{
struct FUtilityPreparedInput;

struct FUtilityPreparedLane
{
	const FUtilityPreparedInput* Input = nullptr;
	std::optional<FUtilityIndex> IncumbentIndex;
	std::optional<FUtilitySelection> Incumbent;
	std::optional<FUtilitySelection> Best;
};
}
