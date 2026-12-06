#pragma once

#include "Goap/GoapTypes.h"

#include <cstddef>

namespace Nexus::GOAP::Tests
{
struct FGoapReferenceNode
{
	FGoapFactMask State = 0;
	FGoapPlanCost Cost = 0;
	std::size_t Depth = 0;
	std::size_t Parent = 0;
	FGoapActionId Action = 0;
};
}
