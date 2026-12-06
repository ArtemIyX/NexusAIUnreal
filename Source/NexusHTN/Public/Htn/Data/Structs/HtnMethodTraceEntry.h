#pragma once

#include "Htn/HtnTypes.h"

namespace Nexus::HTN
{
struct FHtnMethodTraceEntry
{
	FHtnTaskId Compound = InvalidHtnIndex;
	FHtnMethodId Method = InvalidHtnIndex;
	FHtnDepth Depth = 0;

	[[nodiscard]] bool operator==(const FHtnMethodTraceEntry&) const = default;
};
}
