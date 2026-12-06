#pragma once

#include "HtnAgendaNode.h"
#include "Htn/HtnTypes.h"

#include <cstddef>

namespace Nexus::HTN
{
struct FHtnChoice
{
	FHtnTaskId Compound = InvalidHtnIndex;
	FHtnDepth Depth = 0;
	FHtnFactMask Facts = 0;
	std::size_t AgendaCursor = FHtnAgendaNode::NoNode;
	std::size_t ArenaCount = 0;
	std::size_t StepCount = 0;
	std::size_t TraceCount = 0;
	FHtnMethodId NextMethod = 0;
	FHtnMethodId EndMethod = 0;
};
}
