#include "ConditionStackVerifier.h"

#include "ConditionInstruction.h"

namespace Nexus::ConditionVM
{
EConditionPrepareError FConditionStackVerifier::Apply(
	FConditionInstruction& Instruction, const EConditionValueType ReturnType, FConditionStackState& State) noexcept
{
	switch (Instruction.Opcode)
	{
		case EConditionOpcode::PushBool:
		case EConditionOpcode::LoadAgentBool:
		case EConditionOpcode::LoadSquadBool:
		case EConditionOpcode::EventSet:
			return Push(State, EConditionValueType::Bool);
		case EConditionOpcode::PushInt32:
		case EConditionOpcode::LoadAgentInt32:
		case EConditionOpcode::LoadSquadInt32:
			return Push(State, EConditionValueType::Int32);
		case EConditionOpcode::PushFloat32:
		case EConditionOpcode::LoadAgentFloat32:
		case EConditionOpcode::LoadSquadFloat32:
			return Push(State, EConditionValueType::Float32);
		case EConditionOpcode::CompareLess:
		case EConditionOpcode::CompareLessEqual:
		case EConditionOpcode::CompareGreater:
		case EConditionOpcode::CompareGreaterEqual:
		case EConditionOpcode::CompareEqual:
		case EConditionOpcode::CompareNotEqual:
			return ApplyComparison(State, Instruction);
		case EConditionOpcode::Add:
		case EConditionOpcode::Subtract:
		case EConditionOpcode::Multiply:
		case EConditionOpcode::Divide:
		case EConditionOpcode::Min:
		case EConditionOpcode::Max:
			return ApplyTyped(State, EConditionValueType::Float32, Binary);
		case EConditionOpcode::Abs:
		case EConditionOpcode::Clamp01:
			return ApplyTyped(State, EConditionValueType::Float32, Unary);
		case EConditionOpcode::And:
		case EConditionOpcode::Or:
			return ApplyTyped(State, EConditionValueType::Bool, Binary);
		case EConditionOpcode::Not:
			return ApplyTyped(State, EConditionValueType::Bool, Unary);
		case EConditionOpcode::JumpIfFalse:
		case EConditionOpcode::JumpIfTrue:
		{
			const EConditionPrepareError Error = ApplyTyped(State, EConditionValueType::Bool, Unary);
			if (Error == EConditionPrepareError::None)
			{
				--State.Depth;
			}
			return Error;
		}
		case EConditionOpcode::Jump:
			return EConditionPrepareError::None;
		case EConditionOpcode::Return:
			return State.Depth == Unary && State.Types.front() == ReturnType
					 ? EConditionPrepareError::None
					 : EConditionPrepareError::InvalidReturnStack;
		case EConditionOpcode::Invalid:
			break;
	}
	return EConditionPrepareError::UnknownOpcode;
}

EConditionPrepareError FConditionStackVerifier::Push(
	FConditionStackState& State, const EConditionValueType Type) noexcept
{
	if (State.Depth == FConditionAbi::MaxStackSlots)
	{
		return EConditionPrepareError::StackOverflow;
	}
	State.Types[State.Depth] = Type;
	++State.Depth;
	return EConditionPrepareError::None;
}

EConditionPrepareError FConditionStackVerifier::ApplyTyped(
	FConditionStackState& State, const EConditionValueType Type, const FConditionStackDepth Arity) noexcept
{
	if (State.Depth < Arity)
	{
		return EConditionPrepareError::StackUnderflow;
	}
	const FConditionStackDepth First = State.Depth - Arity;
	for (FConditionStackDepth Index = First; Index < State.Depth; ++Index)
	{
		if (State.Types[Index] != Type)
		{
			return EConditionPrepareError::StackTypeMismatch;
		}
	}
	State.Depth = First + Unary;
	return EConditionPrepareError::None;
}

EConditionPrepareError FConditionStackVerifier::ApplyComparison(
	FConditionStackState& State, FConditionInstruction& Instruction) noexcept
{
	if (State.Depth < Binary)
	{
		return EConditionPrepareError::StackUnderflow;
	}
	const EConditionValueType Left = State.Types[State.Depth - Binary];
	const EConditionValueType Right = State.Types[State.Depth - Unary];
	if (Left != Right
		|| (Left == EConditionValueType::Bool && Instruction.Opcode != EConditionOpcode::CompareEqual
			&& Instruction.Opcode != EConditionOpcode::CompareNotEqual))
	{
		return EConditionPrepareError::StackTypeMismatch;
	}
	Instruction.ComparisonType = Left;
	--State.Depth;
	State.Types[State.Depth - Unary] = EConditionValueType::Bool;
	return EConditionPrepareError::None;
}
}
