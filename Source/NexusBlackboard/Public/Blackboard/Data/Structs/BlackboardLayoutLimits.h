#pragma once

#include "Blackboard/BlackboardAbi.h"

#include <cstddef>

namespace Nexus::Blackboard
{
struct FBlackboardLayoutLimits
{
	std::size_t MaxKeys = FBlackboardAbi::DefaultKeyLimit;
	std::size_t MaxAgentBytes = FBlackboardAbi::DefaultAgentByteLimit;
	std::size_t MaxSquadBytes = FBlackboardAbi::DefaultSquadByteLimit;
};
}
