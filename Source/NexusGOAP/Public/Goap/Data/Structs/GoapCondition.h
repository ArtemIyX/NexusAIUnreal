#pragma once

#include "Goap/GoapTypes.h"

namespace Nexus::GOAP
{
struct FGoapCondition
{
	FGoapFactMask RequiredTrue = 0;
	FGoapFactMask RequiredFalse = 0;
};
}
