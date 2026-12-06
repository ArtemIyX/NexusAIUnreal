#pragma once

#include "Goap/GoapTypes.h"

struct FGoapCondition
{
	FGoapFactMask RequiredTrue = 0;
	FGoapFactMask RequiredFalse = 0;
};
