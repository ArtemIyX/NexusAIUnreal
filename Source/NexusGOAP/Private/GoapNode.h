#pragma once

#include "Goap/GoapWorkspace.h"

struct FGoapWorkspace::FNode
{
	FGoapFactMask State = 0;
	FGoapPlanCost Cost = 0;
	std::size_t Depth = 0;
	std::size_t ParentIndex = NoNode;
	FGoapActionId ActionId = 0;
};
