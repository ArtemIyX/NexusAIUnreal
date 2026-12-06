#pragma once

#include "Htn/Data/Structs/HtnTaskRef.h"
#include "Htn/HtnTypes.h"

#include <cstddef>
#include <limits>

namespace Nexus::HTN
{
struct FHtnAgendaNode
{
	static constexpr std::size_t NoNode = std::numeric_limits<std::size_t>::max();

	FHtnTaskRef Task;
	FHtnDepth Depth = 0;
	std::size_t Next = NoNode;
};
}
