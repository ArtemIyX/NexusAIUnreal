#include "UtilityConditionCode.h"

#include <bit>

namespace Nexus::Utility
{
void FUtilityConditionCode::AddClause(const FUtilityBoundFact& Binding, EUtilityFactType Type,
	const FUtilityGateClause& Clause) noexcept
{
	using FOpcode = ConditionVM::EConditionOpcode;
	Load(FOpcode::LoadAgentBool, Binding.AvailableOffset);
	AddComparison(Binding, Type, Clause);
	Opcode(FOpcode::And);
}

void FUtilityConditionCode::AddComparison(const FUtilityBoundFact& Binding, EUtilityFactType Type,
	const FUtilityGateClause& Clause) noexcept
{
	using FOpcode = ConditionVM::EConditionOpcode;
	switch (Type)
	{
	case EUtilityFactType::Bool:
		Load(FOpcode::LoadAgentBool, Binding.ValueOffset);
		LiteralBool(Clause.Operand != 0.0);
		break;
	case EUtilityFactType::Int32:
		Load(FOpcode::LoadAgentInt32, Binding.ValueOffset);
		Literal32(FOpcode::PushInt32, std::bit_cast<std::uint32_t>(static_cast<std::int32_t>(Clause.Operand)));
		break;
	case EUtilityFactType::Float32:
		Load(FOpcode::LoadAgentFloat32, Binding.ValueOffset);
		Literal32(FOpcode::PushFloat32, std::bit_cast<std::uint32_t>(static_cast<float>(Clause.Operand)));
		break;
	}
	constexpr std::array<FOpcode, 6> Ops{FOpcode::CompareEqual, FOpcode::CompareNotEqual, FOpcode::CompareLess,
		FOpcode::CompareLessEqual, FOpcode::CompareGreater, FOpcode::CompareGreaterEqual};
	Opcode(Ops[static_cast<std::uint8_t>(Clause.Comparison)]);
}

void FUtilityConditionCode::Opcode(ConditionVM::EConditionOpcode Opcode) noexcept
{
	Byte(static_cast<std::uint8_t>(Opcode));
}

void FUtilityConditionCode::LiteralBool(bool bValue) noexcept
{
	Opcode(ConditionVM::EConditionOpcode::PushBool);
	Byte(bValue ? 1 : 0);
}

void FUtilityConditionCode::Byte(std::uint8_t Value) noexcept
{
	Bytes[Size++] = static_cast<std::byte>(Value);
}

void FUtilityConditionCode::Load(ConditionVM::EConditionOpcode Operation, Blackboard::FBlackboardOffset Offset) noexcept
{
	constexpr FUtilityIndex BitsPerByte = 8;
	Opcode(Operation);
	for (FUtilityIndex Index = 0; Index < sizeof(Offset); ++Index)
	{
		Byte(static_cast<std::uint8_t>(Offset >> (Index * BitsPerByte)));
	}
}

void FUtilityConditionCode::Literal32(ConditionVM::EConditionOpcode Operation, std::uint32_t Value) noexcept
{
	constexpr FUtilityIndex BitsPerByte = 8;
	Opcode(Operation);
	for (FUtilityIndex Index = 0; Index < sizeof(Value); ++Index)
	{
		Byte(static_cast<std::uint8_t>(Value >> (Index * BitsPerByte)));
	}
}
}
