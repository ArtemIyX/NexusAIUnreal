#include "ConditionInterpreter.h"

#include "ConditionVM/Bytecode/ConditionInstruction.h"

#include <bit>
#include <type_traits>
#include <variant>

namespace Nexus::ConditionVM
{
FConditionEvalDiagnostic FConditionInterpreter::Step(
	const FConditionInstruction& Instruction, FConditionInstructionIndex& Next) noexcept
{
	switch (Instruction.Opcode)
	{
		case EConditionOpcode::PushBool:
			Push(Instruction.Immediate != 0);
			break;
		case EConditionOpcode::PushInt32:
			Push(std::bit_cast<std::int32_t>(Instruction.Immediate));
			break;
		case EConditionOpcode::PushFloat32:
			Push(std::bit_cast<float>(Instruction.Immediate));
			break;
		case EConditionOpcode::LoadAgentBool:
		case EConditionOpcode::LoadSquadBool:
			return Load<bool>(Instruction);
		case EConditionOpcode::LoadAgentInt32:
		case EConditionOpcode::LoadSquadInt32:
			return Load<std::int32_t>(Instruction);
		case EConditionOpcode::LoadAgentFloat32:
		case EConditionOpcode::LoadSquadFloat32:
			return Load<float>(Instruction);
		case EConditionOpcode::CompareLess:
		case EConditionOpcode::CompareLessEqual:
		case EConditionOpcode::CompareGreater:
		case EConditionOpcode::CompareGreaterEqual:
		case EConditionOpcode::CompareEqual:
		case EConditionOpcode::CompareNotEqual:
			ApplyComparison(Instruction.Opcode);
			break;
		case EConditionOpcode::Add:
		case EConditionOpcode::Subtract:
		case EConditionOpcode::Multiply:
		case EConditionOpcode::Divide:
		case EConditionOpcode::Min:
		case EConditionOpcode::Max:
			return ApplyFloatBinary(Instruction.Opcode);
		case EConditionOpcode::Abs:
		case EConditionOpcode::Clamp01:
			ApplyFloatUnary(Instruction.Opcode);
			break;
		case EConditionOpcode::And:
		case EConditionOpcode::Or:
			ApplyBoolBinary(Instruction.Opcode);
			break;
		case EConditionOpcode::Not:
			Push(!std::get<bool>(Pop()));
			break;
		case EConditionOpcode::EventSet:
			Push((Context.PendingEvents & Instruction.Immediate) != 0);
			break;
		case EConditionOpcode::Jump:
			Next = Instruction.Target;
			break;
		case EConditionOpcode::JumpIfFalse:
		case EConditionOpcode::JumpIfTrue:
		{
			const bool bIsTrue = std::get<bool>(Pop());
			if (bIsTrue == (Instruction.Opcode == EConditionOpcode::JumpIfTrue))
			{
				Next = Instruction.Target;
			}
			break;
		}
		case EConditionOpcode::Return:
			break;
		case EConditionOpcode::Invalid:
			NEXUS_CHECKF(false, "Unexpected condition bytecode operation");
			return {EConditionEvalError::UnpreparedProgram};
	}
	return {};
}

template <typename T>
FConditionEvalDiagnostic FConditionInterpreter::Load(const FConditionInstruction& Instruction) noexcept
{
	T Value{};
	const Blackboard::FBlackboardView& View = GetLoadView(Instruction.Opcode);
	const Blackboard::TBlackboardKey<T>& Key = std::get<Blackboard::TBlackboardKey<T>>(Instruction.Key);
	const Blackboard::EBlackboardAccessError Error = View.Read(Key, Value);
	if (Error != Blackboard::EBlackboardAccessError::None)
	{
		const EConditionEvalError Code =
			std::is_same_v<T, float> && Error == Blackboard::EBlackboardAccessError::InvalidValue
				? EConditionEvalError::NonFiniteInput
				: EConditionEvalError::BlackboardReadFailed;
		return {Code, Instruction.Offset, Instruction.Opcode, Error};
	}
	Push(Value);
	return {};
}

const Blackboard::FBlackboardView& FConditionInterpreter::GetLoadView(const EConditionOpcode Opcode) const noexcept
{
	const bool bIsSquad = Opcode >= EConditionOpcode::LoadSquadBool && Opcode <= EConditionOpcode::LoadSquadFloat32;
	return bIsSquad ? Context.Squad : Context.Agent;
}
}
