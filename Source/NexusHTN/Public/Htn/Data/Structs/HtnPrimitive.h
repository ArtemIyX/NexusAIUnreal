#pragma once

#include "Htn/Data/Structs/HtnCondition.h"
#include "Htn/Data/Structs/HtnEffects.h"
#include "Htn/HtnTypes.h"

namespace Nexus::HTN
{
struct FHtnPrimitive
{
	FHtnCondition Condition;
	FHtnEffects Effects;
	FHtnOperatorId OperatorId = InvalidHtnIndex;
	FHtnPayloadId PayloadId = 0;
};
}
