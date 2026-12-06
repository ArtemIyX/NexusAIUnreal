#pragma once

#include "Blackboard/Data/Enums/BlackboardAccessError.h"
#include "ConditionVM/ConditionAbi.h"
#include "ConditionVM/Data/Enums/ConditionEvalError.h"
#include "ConditionVM/Data/Enums/ConditionOpcode.h"

namespace Nexus::ConditionVM
{
struct FConditionEvalDiagnostic
{
	EConditionEvalError Error = EConditionEvalError::None;
	FConditionByteOffset Offset = FConditionAbi::InvalidByteOffset;
	EConditionOpcode Opcode = EConditionOpcode::Invalid;
	Blackboard::EBlackboardAccessError BlackboardError = Blackboard::EBlackboardAccessError::None;
};
}
