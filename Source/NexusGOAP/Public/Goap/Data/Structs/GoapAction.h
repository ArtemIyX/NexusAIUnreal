#pragma once

#include "Goap/Data/Structs/GoapCondition.h"
#include "Goap/Data/Structs/GoapEffect.h"
#include "Goap/GoapTypes.h"

namespace Nexus::GOAP
{
struct FGoapAction
{
	FGoapActionId Id = 0;
	FGoapCondition Precondition;
	FGoapEffect Effect;
	FGoapActionCost Cost = 1;
};
}
