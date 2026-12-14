#pragma once

#include "Blackboard/BlackboardAbi.h"

#include <cstddef>
#include <limits>

namespace Nexus::Blackboard
{
struct FBlackboardLayoutLimits
{
	std::size_t MaxKeys = FBlackboardAbi::DefaultKeyLimit;
	std::size_t MaxAgentBytes = FBlackboardAbi::DefaultAgentByteLimit;
	std::size_t MaxSquadBytes = FBlackboardAbi::DefaultSquadByteLimit;
	std::size_t MaxPreparationBytes = std::numeric_limits<std::size_t>::max();
};
}
