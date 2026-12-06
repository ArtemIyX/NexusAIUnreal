#pragma once

#include "Blackboard/Data/Enums/BlackboardAccessError.h"
#include "ConditionVM/ConditionAbi.h"
#include "ConditionVM/Data/ConditionValue.h"
#include "ConditionVM/Data/Enums/ConditionEvalError.h"
#include "ConditionVM/Data/Enums/ConditionOpcode.h"

namespace Nexus::ConditionVM
{
struct FConditionTraceEntry
{
	FConditionByteOffset Offset = FConditionAbi::InvalidByteOffset;
	EConditionOpcode Opcode = EConditionOpcode::Invalid;
	FConditionByteOffset NextOffset = FConditionAbi::InvalidByteOffset;
	FConditionValue Value;
	EConditionEvalError Error = EConditionEvalError::None;
	Blackboard::EBlackboardAccessError BlackboardError = Blackboard::EBlackboardAccessError::None;
};
}
