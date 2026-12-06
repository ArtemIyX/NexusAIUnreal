#include "ConditionAvx2Interpreter.h"

#if NEXUSCONDITIONVM_HAS_AVX2
#include "ConditionAvx2Ops.h"
#include "ConditionBatchBackend.h"
#include "ConditionBatchBindings.h"
#include "ConditionBatchStaging.h"
#include "ConditionInstruction.h"
#include "ConditionVM/Data/Structs/ConditionContext.h"
#include "ConditionVmInsights.h"

#include <bit>
#include <cstdint>
#include <cstring>

namespace Nexus::ConditionVM
{
NEXUSCONDITIONVM_AVX2_ENTRY bool FConditionBatchBackend::Evaluate(
	const std::span<const FConditionInstruction> Instructions, FConditionBatchPacket::FInputs Inputs,
	FConditionBatchPacket::FWords& OutWords) noexcept
{
	NEXUSCONDITIONVM_CPU_SCOPE(NexusConditionVM_VectorPacket);
	FConditionAvx2Interpreter Interpreter;
	return Interpreter.Evaluate(Instructions, Inputs, OutWords);
}

NEXUSCONDITIONVM_AVX2_TARGET bool FConditionAvx2Interpreter::Evaluate(
	const std::span<const FConditionInstruction> Instructions, FConditionBatchPacket::FInputs Inputs,
	FConditionBatchPacket::FWords& OutWords) noexcept
{
	for (std::size_t Index = 0; Index < Instructions.size();)
	{
		const FConditionInstruction& Instruction = Instructions[Index];
		if (Instruction.Opcode == EConditionOpcode::Return)
		{
			assert(Depth == 1);
			std::memcpy(OutWords.data(), &Stack[0], sizeof(Stack[0]));
			return true;
		}
#if NEXUSCONDITIONVM_BATCH_MODE == 2
		if (Instruction.BatchFusion != EConditionBatchFusion::None)
		{
			if (!StepFused(Instructions.subspan(Index, Instruction.BatchWidth), Inputs))
			{
				return false;
			}
			Index += Instruction.BatchWidth;
			continue;
		}
#endif
		if (!Step(Instruction, Inputs))
		{
			return false;
		}
		++Index;
	}
	return false;
}

NEXUSCONDITIONVM_AVX2_TARGET bool FConditionAvx2Interpreter::Step(
	const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs) noexcept
{
	switch (Instruction.Opcode)
	{
		case EConditionOpcode::PushBool:
			Push(_mm256_set1_epi32(Instruction.Immediate != 0 ? FConditionAvx2Ops::TrueMask : 0));
			break;
		case EConditionOpcode::PushInt32:
		case EConditionOpcode::PushFloat32:
			Push(_mm256_set1_epi32(std::bit_cast<std::int32_t>(Instruction.Immediate)));
			break;
		case EConditionOpcode::LoadAgentBool:
		case EConditionOpcode::LoadAgentInt32:
		case EConditionOpcode::LoadAgentFloat32:
		case EConditionOpcode::LoadSquadBool:
		case EConditionOpcode::LoadSquadInt32:
		case EConditionOpcode::LoadSquadFloat32:
		{
			FConditionBatchPacket::FWords Words;
			if (!FConditionBatchStaging::Load(Instruction, Inputs, Words))
			{
				return false;
			}
			Push(LoadWords(Words));
			break;
		}
		case EConditionOpcode::CompareLess:
		case EConditionOpcode::CompareLessEqual:
		case EConditionOpcode::CompareGreater:
		case EConditionOpcode::CompareGreaterEqual:
		case EConditionOpcode::CompareEqual:
		case EConditionOpcode::CompareNotEqual:
		{
			const __m256i Right = Pop();
			const __m256i Left = Pop();
			Push(FConditionAvx2Ops::Compare(Instruction.Opcode, Instruction.ComparisonType, Left, Right));
			break;
		}
		case EConditionOpcode::Add:
		case EConditionOpcode::Subtract:
		case EConditionOpcode::Multiply:
		case EConditionOpcode::Divide:
		case EConditionOpcode::Min:
		case EConditionOpcode::Max:
		{
			const __m256i Right = Pop();
			const __m256i Left = Pop();
			__m256i Value;
			if (!FConditionAvx2Ops::ApplyFloatBinary(Instruction.Opcode, Left, Right, Value))
			{
				return false;
			}
			Push(Value);
			break;
		}
		case EConditionOpcode::Abs:
		case EConditionOpcode::Clamp01:
			Push(FConditionAvx2Ops::ApplyFloatUnary(Instruction.Opcode, Pop()));
			break;
		case EConditionOpcode::And:
		case EConditionOpcode::Or:
		{
			const __m256i Right = Pop();
			const __m256i Left = Pop();
			Push(Instruction.Opcode == EConditionOpcode::And ? _mm256_and_si256(Left, Right)
															 : _mm256_or_si256(Left, Right));
			break;
		}
		case EConditionOpcode::Not:
			Push(FConditionAvx2Ops::Not(Pop()));
			break;
		case EConditionOpcode::EventSet:
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
			Push(TestEvents(Instruction, Inputs.Contexts));
#else
			Push(TestEvents(Instruction, Inputs));
#endif
			break;
		case EConditionOpcode::Jump:
		case EConditionOpcode::JumpIfFalse:
		case EConditionOpcode::JumpIfTrue:
		case EConditionOpcode::Return:
		case EConditionOpcode::Invalid:
			return false;
	}
	return true;
}

NEXUSCONDITIONVM_AVX2_TARGET __m256i FConditionAvx2Interpreter::LoadWords(
	const FConditionBatchPacket::FWords& Words) noexcept
{
	__m256i Value;
	static_assert(sizeof(Value) == sizeof(Words));
	std::memcpy(&Value, Words.data(), sizeof(Value));
	return Value;
}

NEXUSCONDITIONVM_AVX2_TARGET __m256i FConditionAvx2Interpreter::TestEvents(
	const FConditionInstruction& Instruction, const FConditionBatchPacket::FContexts Contexts) noexcept
{
	FConditionBatchPacket::FWords Events;
	for (std::size_t Lane = 0; Lane < Contexts.size(); ++Lane)
	{
		Events[Lane] = Contexts[Lane].PendingEvents;
	}
	const __m256i Selected =
		_mm256_and_si256(LoadWords(Events), _mm256_set1_epi32(std::bit_cast<std::int32_t>(Instruction.Immediate)));
	return FConditionAvx2Ops::Not(_mm256_cmpeq_epi32(Selected, _mm256_setzero_si256()));
}
}
#endif
