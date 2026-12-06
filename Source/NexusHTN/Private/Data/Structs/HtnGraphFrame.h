#pragma once

#include "Htn/HtnTypes.h"

namespace Nexus::HTN
{
struct FHtnGraphFrame
{
	FHtnTaskId Compound;
	FHtnMethodId Method;
	FHtnIndex NextSubtask;
	FHtnDepth Depth = 1;
};
}
