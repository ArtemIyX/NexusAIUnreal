#pragma once

#include "Goap/GoapCondition.h"
#include "Goap/GoapEffect.h"
#include "Goap/GoapTypes.h"

struct FGoapAction
{
	FGoapActionId Id = 0;
	FGoapCondition Precondition;
	FGoapEffect Effect;
	FGoapActionCost Cost = 1;
};
