#pragma once

#include "ConditionVM/Data/Enums/ConditionEvalError.h"
#include "ConditionVM/Data/Enums/ConditionOpcode.h"

#include <cstdint>

namespace Nexus::ConditionVM
{
class FConditionNumeric
{
public:
	[[nodiscard]] static bool IsFiniteBits(std::uint32_t Bits) noexcept;
	[[nodiscard]] static EConditionEvalError ApplyBinary(
		EConditionOpcode Opcode, float Left, float Right, float& OutValue) noexcept;
	[[nodiscard]] static float ApplyUnary(EConditionOpcode Opcode, float Value) noexcept;

private:
	[[nodiscard]] static float ComputeBinary(EConditionOpcode Opcode, float Left, float Right) noexcept;
};
}
