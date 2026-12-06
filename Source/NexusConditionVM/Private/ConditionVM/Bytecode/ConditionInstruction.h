#pragma once

#include "Blackboard/BlackboardKey.h"
#include "ConditionVM/Batch/ConditionBatchFusion.h"
#include "ConditionValueType.h"
#include "ConditionVM/ConditionAbi.h"
#include "ConditionVM/Data/Enums/ConditionOpcode.h"

#include <cstdint>
#include <limits>
#include <variant>

namespace Nexus::ConditionVM
{
struct FConditionInstruction
{
	static constexpr FConditionInstructionIndex InvalidTarget = std::numeric_limits<FConditionInstructionIndex>::max();

	FConditionByteOffset Offset = 0;
	EConditionOpcode Opcode = EConditionOpcode::Invalid;
	EConditionValueType ComparisonType = EConditionValueType::None;
	FConditionInstructionIndex Target = InvalidTarget;
	EConditionBatchFusion BatchFusion = EConditionBatchFusion::None;
	std::uint8_t BatchWidth = 1;
	FConditionStackDepth EntryDepth = 0;
	FConditionInstructionIndex Column = InvalidTarget;
	std::uint32_t Immediate = 0;
	std::variant<std::monostate, Blackboard::TBlackboardKey<bool>, Blackboard::TBlackboardKey<std::int32_t>,
		Blackboard::TBlackboardKey<float>>
		Key;
};
}