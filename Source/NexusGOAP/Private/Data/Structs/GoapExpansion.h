#pragma once

#include "Goap/GoapPlanner.h"

namespace Nexus::GOAP
{
struct FGoapPlanner::FExpansion
{
	const FGoapRequest& Request;
	FGoapWorkspace& Workspace;
	FGoapCounters& Counters;
	std::size_t ParentIndex;
	FGoapFactMask State;
	FGoapPlanCost Cost;
	std::size_t NextDepth;
};
}
