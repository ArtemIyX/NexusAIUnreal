#pragma once

#include "Htn/HtnTypes.h"

namespace Nexus::HTN
{
struct FHtnCondition
{
	FHtnFactMask RequiredTrue = 0;
	FHtnFactMask RequiredFalse = 0;
};
}
