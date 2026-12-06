#pragma once

#include "Goap/GoapTypes.h"

#include <cstddef>
#include <limits>

namespace Nexus::GOAP
{
struct FGoapLimits
{
	static constexpr std::size_t DefaultDepth = 8;
	static constexpr std::size_t DefaultNodeBudget = 256;
	static constexpr FGoapPlanCost DefaultMaxCost = std::numeric_limits<FGoapPlanCost>::max();
	static constexpr std::size_t MaxSupportedDepth = 12;
	static constexpr std::size_t MinSupportedNodes = 1;
	static constexpr std::size_t MaxSupportedNodes = 1024;
	static constexpr std::size_t MaxActions = 256;

	// Inclusive ceilings. The root and each admitted improvement consume a node.
	std::size_t MaxDepth = DefaultDepth;
	std::size_t NodeBudget = DefaultNodeBudget;
	FGoapPlanCost MaxCost = DefaultMaxCost;
};
}
