#pragma once

#include "Blackboard/Data/BlackboardTypes.h"

#include <limits>

namespace Nexus::Blackboard
{
class FBlackboardAbi
{
public:
	static constexpr std::uint16_t Version = 1;
	static constexpr FBlackboardKeyId InvalidKey = std::numeric_limits<FBlackboardKeyId>::max();
	static constexpr FBlackboardWriterId InvalidWriter = 0;
	static constexpr FBlackboardSize StrideAlignment = 16;
	static constexpr FBlackboardKeyId DefaultKeyLimit = 256;
	static constexpr FBlackboardSize DefaultAgentByteLimit = 512;
	static constexpr FBlackboardSize DefaultSquadByteLimit = 1024;
};
}
