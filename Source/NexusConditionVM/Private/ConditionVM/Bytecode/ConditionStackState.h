#pragma once

#include "ConditionValueType.h"
#include "ConditionVM/ConditionAbi.h"

#include <array>

namespace Nexus::ConditionVM
{
struct FConditionStackState
{
	std::array<EConditionValueType, FConditionAbi::MaxStackSlots> Types{};
	FConditionStackDepth Depth = 0;
	bool bIsReachable = false;
};
}
