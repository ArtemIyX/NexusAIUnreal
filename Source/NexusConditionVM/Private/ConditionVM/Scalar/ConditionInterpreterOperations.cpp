#include "ConditionInterpreter.h"

#include "ConditionNumeric.h"

#include <cstdint>
#include <variant>

namespace Nexus::ConditionVM
{
void FConditionInterpreter::ApplyBoolBinary(const EConditionOpcode Opcode) noexcept
{
	const bool bIsRightTrue = std::get<bool>(Pop());
	const bool bIsLeftTrue = std::get<bool>(Pop());
	Push(Opcode == EConditionOpcode::And ? bIsLeftTrue && bIsRightTrue : bIsLeftTrue || bIsRightTrue);
}

void FConditionInterpreter::ApplyComparison(const EConditionOpcode Opcode) noexcept
{
	const FConditionValue Right = Pop();
	const FConditionValue Left = Pop();
	const std::int32_t* const IntValue = std::get_if<std::int32_t>(&Left);
	if (IntValue != nullptr)
	{
		Push(Compare(Opcode, *IntValue, std::get<std::int32_t>(Right)));
		return;
	}
	const float* const FloatValue = std::get_if<float>(&Left);
	if (FloatValue != nullptr)
	{
		Push(Compare(Opcode, *FloatValue, std::get<float>(Right)));
		return;
	}
	const bool bIsEqual = std::get<bool>(Left) == std::get<bool>(Right);
	Push(Opcode == EConditionOpcode::CompareEqual ? bIsEqual : !bIsEqual);
}

template <typename T>
bool FConditionInterpreter::Compare(const EConditionOpcode Opcode, const T Left, const T Right) noexcept
{
	switch (Opcode)
	{
		case EConditionOpcode::CompareLess:
			return Left < Right;
		case EConditionOpcode::CompareLessEqual:
			return Left <= Right;
		case EConditionOpcode::CompareGreater:
			return Left > Right;
		case EConditionOpcode::CompareGreaterEqual:
			return Left >= Right;
		case EConditionOpcode::CompareEqual:
			return Left == Right;
		case EConditionOpcode::CompareNotEqual:
			return Left != Right;
		default:
			NEXUS_CHECKF(false, "Unexpected condition bytecode operation");
			return false;
	}
}

FConditionEvalDiagnostic FConditionInterpreter::ApplyFloatBinary(const EConditionOpcode Opcode) noexcept
{
	const float Right = std::get<float>(Pop());
	const float Left = std::get<float>(Pop());
	float Value = 0.0F;
	const EConditionEvalError Error = FConditionNumeric::ApplyBinary(Opcode, Left, Right, Value);
	if (Error == EConditionEvalError::None)
	{
		Push(Value);
	}
	return {Error};
}

void FConditionInterpreter::ApplyFloatUnary(const EConditionOpcode Opcode) noexcept
{
	const float Value = std::get<float>(Pop());
	Push(FConditionNumeric::ApplyUnary(Opcode, Value));
}
}
