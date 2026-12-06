#pragma once

#include "ConditionVM/ConditionAbi.h"
#include "ConditionVM/Data/Enums/ConditionOpcode.h"

namespace Nexus::ConditionVM
{
struct FConditionInstructionInfo
{
	FConditionByteOffset Offset = FConditionAbi::InvalidByteOffset;
	EConditionOpcode Opcode = EConditionOpcode::Invalid;
	FConditionByteOffset BranchTargetOffset = FConditionAbi::InvalidByteOffset;
};
}
