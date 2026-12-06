#pragma once

#include "Htn/Data/Structs/HtnCondition.h"
#include "Htn/HtnTypes.h"

namespace Nexus::HTN
{
struct FHtnMethod
{
	FHtnCondition Condition;
	FHtnPriority Priority = 0;
	FHtnIndex FirstSubtask = 0;
	FHtnIndex SubtaskCount = 0;
};
}
