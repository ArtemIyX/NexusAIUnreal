#pragma once

#include "ConditionVM/Data/ConditionTypes.h"

#include <limits>

namespace Nexus::ConditionVM
{
class FConditionAbi
{
public:
	static constexpr FConditionAbiVersion Version = 1;
	static constexpr FConditionInstructionIndex MaxInstructions = 256;
	static constexpr FConditionStackDepth MaxStackSlots = 16;
	static constexpr FConditionByteOffset MaxBytecodeBytes = 1280;
	static constexpr FConditionByteOffset InvalidByteOffset = std::numeric_limits<FConditionByteOffset>::max();
};
}
