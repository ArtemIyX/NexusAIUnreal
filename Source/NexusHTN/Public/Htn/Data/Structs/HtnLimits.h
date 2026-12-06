#pragma once

#include "Htn/HtnTypes.h"

namespace Nexus::HTN
{
struct FHtnLimits
{
	FHtnOperationCount MaxOperations = HtnDefaultMaxOperations;
	FHtnDepth MaxDepth = HtnHardMaxDepth;
};
}
