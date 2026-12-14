#include "ConditionNumeric.h"

#include <bit>
#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <limits>

namespace Nexus::ConditionVM
{
static_assert(sizeof(float) == sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559);

bool FConditionNumeric::IsFiniteBits(const std::uint32_t Bits) noexcept
{
	constexpr std::uint32_t ExponentMask = 0x7F800000;
	return (Bits & ExponentMask) != ExponentMask;
}

EConditionEvalError FConditionNumeric::ApplyBinary(
	const EConditionOpcode Opcode, const float Left, const float Right, float& OutValue) noexcept
{
	if (Opcode == EConditionOpcode::Divide && Right == 0.0F)
	{
		return EConditionEvalError::DivisionByZero;
	}
	const float Value = ComputeBinary(Opcode, Left, Right);
	if (!IsFiniteBits(std::bit_cast<std::uint32_t>(Value)))
	{
		return EConditionEvalError::NonFiniteResult;
	}
	OutValue = Value;
	return EConditionEvalError::None;
}

float FConditionNumeric::ApplyUnary(const EConditionOpcode Opcode, const float Value) noexcept
{
	if (Opcode == EConditionOpcode::Abs)
	{
		constexpr std::uint32_t MagnitudeMask = 0x7FFFFFFF;
		return std::bit_cast<float>(std::bit_cast<std::uint32_t>(Value) & MagnitudeMask);
	}
	NEXUS_CHECKF(Opcode == EConditionOpcode::Clamp01, "Unexpected unary condition opcode");
	if (Value <= 0.0F)
	{
		return 0.0F;
	}
	return Value > 1.0F ? 1.0F : Value;
}

float FConditionNumeric::ComputeBinary(const EConditionOpcode Opcode, const float Left, const float Right) noexcept
{
	switch (Opcode)
	{
		case EConditionOpcode::Add:
			return Left + Right;
		case EConditionOpcode::Subtract:
			return Left - Right;
		case EConditionOpcode::Multiply:
			return Left * Right;
		case EConditionOpcode::Divide:
			return Left / Right;
		case EConditionOpcode::Min:
			return Right < Left ? Right : Left;
		case EConditionOpcode::Max:
			return Left < Right ? Right : Left;
		default:
			NEXUS_CHECKF(false, "Unexpected condition bytecode operation");
			return Left;
	}
}
}
