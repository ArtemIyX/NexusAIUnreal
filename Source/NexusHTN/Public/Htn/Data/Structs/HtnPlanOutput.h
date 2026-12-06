#pragma once

#include "Htn/Data/Structs/HtnMethodTraceEntry.h"
#include "Htn/Data/Structs/HtnPlanStep.h"
#include <span>

namespace Nexus::HTN
{
struct FHtnPlanOutput
{
	std::span<FHtnPlanStep> Steps;
	std::span<FHtnMethodTraceEntry> Trace;
};
}
