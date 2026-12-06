#pragma once

#include "Goap/GoapTypes.h"

namespace NexusGOAP
{
struct FGoapCondition
{
	FGoapFactMask RequiredTrue = 0;
	FGoapFactMask RequiredFalse = 0;
};
}
