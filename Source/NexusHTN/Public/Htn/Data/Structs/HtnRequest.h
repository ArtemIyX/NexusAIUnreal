#pragma once

#include "Htn/Data/Structs/HtnLimits.h"
#include "Htn/Data/Structs/HtnTaskRef.h"
#include "Htn/HtnTypes.h"

namespace Nexus::HTN
{
struct FHtnRequest
{
	FHtnTaskRef Root;
	FHtnFactMask InitialFacts = 0;
	FHtnLimits Limits;
};
}
