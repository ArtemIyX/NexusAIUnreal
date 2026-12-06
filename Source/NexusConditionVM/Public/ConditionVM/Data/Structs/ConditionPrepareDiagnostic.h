#pragma once

#include "ConditionVM/ConditionAbi.h"
#include "ConditionVM/Data/Enums/ConditionOpcode.h"
#include "ConditionVM/Data/Enums/ConditionPrepareError.h"

#include <cstdint>

namespace Nexus::ConditionVM
{
struct FConditionPrepareDiagnostic
{
	EConditionPrepareError Error = EConditionPrepareError::None;
	FConditionByteOffset Offset = FConditionAbi::InvalidByteOffset;
	EConditionOpcode Opcode = EConditionOpcode::Invalid;
	std::uint32_t Operand = 0;
	std::uint16_t Limit = 0;
};
}
