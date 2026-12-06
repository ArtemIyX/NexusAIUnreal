#include "ConditionAvx2Interpreter.h"

#if NEXUSCONDITIONVM_HAS_AVX2
#include "ConditionAvx2Ops.h"
#include "ConditionBatchBackend.h"
#include "ConditionBatchBindings.h"
#include "ConditionInstruction.h"
#include "ConditionVM/Data/Structs/ConditionContext.h"
#include "ConditionVmInsights.h"

#include <bit>
#include <cassert>
#include <cstdint>
#include <cstring>

namespace Nexus::ConditionVM
{
NEXUSCONDITIONVM_AVX2_ENTRY FConditionBatchPacket::FMask FConditionBatchBackend::Evaluate(
	const std::span<const FConditionInstruction> Instructions, FConditionBatchPacket::FInputs Inputs,
	FConditionBatchPacket::FWords& OutWords, const bool bIsBranchless) noexcept
{
	NEXUSCONDITIONVM_CPU_SCOPE(NexusConditionVM_VectorPacket);
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	FConditionAvx2Interpreter Interpreter(Inputs.FailedLanes);
	if (!bIsBranchless)
	{
		return Interpreter.EvaluateUniform(Instructions, Inputs, OutWords);
	}
#else
	FConditionAvx2Interpreter Interpreter;
	assert(bIsBranchless);
	static_cast<void>(bIsBranchless);
#endif
	return Interpreter.Evaluate(Instructions, Inputs, OutWords);
}

NEXUSCONDITIONVM_AVX2_TARGET FConditionBatchPacket::FMask FConditionAvx2Interpreter::Evaluate(
	const std::span<const FConditionInstruction> Instructions, FConditionBatchPacket::FInputs Inputs,
	FConditionBatchPacket::FWords& OutWords) noexcept
{
	for (std::size_t Index = 0; Index < Instructions.size();)
	{
		const FConditionInstruction& Instruction = Instructions[Index];
		if (Instruction.Opcode == EConditionOpcode::Return)
		{
			assert(Stack.HasOneValue());
			const __m256i Result = Stack.GetTop();
			std::memcpy(OutWords.data(), &Result, sizeof(Result));
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
			return FConditionBatchPacket::AllLanes ^ ActiveLanes;
#else
			return 0;
#endif
		}
#if NEXUSCONDITIONVM_BATCH_MODE == 2
		if (Instruction.BatchFusion != EConditionBatchFusion::None)
		{
			if (!StepFused(Instructions.subspan(Index, Instruction.BatchWidth), Inputs))
			{
				return FConditionBatchPacket::AllLanes;
			}
			Index += Instruction.BatchWidth;
			continue;
		}
#endif
		if (!Step(Instruction, Inputs))
		{
			return FConditionBatchPacket::AllLanes;
		}
		++Index;
	}
	return FConditionBatchPacket::AllLanes;
}

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
NEXUSCONDITIONVM_AVX2_TARGET FConditionBatchPacket::FMask FConditionAvx2Interpreter::EvaluateUniform(
	const std::span<const FConditionInstruction> Instructions, FConditionBatchPacket::FInputs Inputs,
	FConditionBatchPacket::FWords& OutWords) noexcept
{
	for (FConditionInstructionIndex Index = 0; Index < Instructions.size();)
	{
		const FConditionInstruction& Instruction = Instructions[Index];
		if (Instruction.Opcode == EConditionOpcode::Return)
		{
			assert(Stack.HasOneValue());
			const __m256i Result = Stack.GetTop();
			std::memcpy(OutWords.data(), &Result, sizeof(Result));
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
			return FConditionBatchPacket::AllLanes ^ ActiveLanes;
#else
			return 0;
#endif
		}
		if (Instruction.Opcode == EConditionOpcode::Jump)
		{
			Index = Instruction.Target;
			continue;
		}
		if (Instruction.Opcode == EConditionOpcode::JumpIfFalse || Instruction.Opcode == EConditionOpcode::JumpIfTrue)
		{
			const FConditionBatchPacket::FMask TrueLanes =
				FConditionAvx2Ops::ExtractLaneMask(Stack.Pop()) & ActiveLanes;
			if (TrueLanes != 0 && TrueLanes != ActiveLanes)
			{
				return FConditionBatchPacket::AllLanes;
			}
			const bool bIsTrue = TrueLanes == ActiveLanes;
			Index = bIsTrue == (Instruction.Opcode == EConditionOpcode::JumpIfTrue) ? Instruction.Target : Index + 1;
			continue;
		}
		if (!Step(Instruction, Inputs))
		{
			return FConditionBatchPacket::AllLanes;
		}
		++Index;
	}
	return FConditionBatchPacket::AllLanes;
}
#endif

NEXUSCONDITIONVM_AVX2_INLINE bool FConditionAvx2Interpreter::Step(
	const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs) noexcept
{
	switch (Instruction.Opcode)
	{
		case EConditionOpcode::PushBool:
			Stack.Push(_mm256_set1_epi32(Instruction.Immediate != 0 ? FConditionAvx2Ops::TrueMask : 0));
			break;
		case EConditionOpcode::PushInt32:
		case EConditionOpcode::PushFloat32:
			Stack.Push(_mm256_set1_epi32(std::bit_cast<std::int32_t>(Instruction.Immediate)));
			break;
		case EConditionOpcode::LoadAgentBool:
		case EConditionOpcode::LoadAgentInt32:
		case EConditionOpcode::LoadAgentFloat32:
		case EConditionOpcode::LoadSquadBool:
		case EConditionOpcode::LoadSquadInt32:
		case EConditionOpcode::LoadSquadFloat32:
		{
			__m256i Value;
			if (!LoadBoardOperand(Instruction, Inputs, Value))
			{
				return false;
			}
			Stack.Push(Value);
			break;
		}
		case EConditionOpcode::CompareLess:
		case EConditionOpcode::CompareLessEqual:
		case EConditionOpcode::CompareGreater:
		case EConditionOpcode::CompareGreaterEqual:
		case EConditionOpcode::CompareEqual:
		case EConditionOpcode::CompareNotEqual:
		{
			Stack.MergeTopTwo(FConditionAvx2Ops::Compare(
				Instruction.Opcode, Instruction.ComparisonType, Stack.GetSecond(), Stack.GetTop()));
			break;
		}
		case EConditionOpcode::Add:
		case EConditionOpcode::Subtract:
		case EConditionOpcode::Multiply:
		case EConditionOpcode::Divide:
		case EConditionOpcode::Min:
		case EConditionOpcode::Max:
		{
			__m256i Value;
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
			ActiveLanes &= ~FConditionAvx2Ops::ApplyFloatBinary(
				Instruction.Opcode, Stack.GetSecond(), Stack.GetTop(), Value, ActiveLanes);
			if (ActiveLanes == 0)
#else
			if (!FConditionAvx2Ops::ApplyFloatBinary(Instruction.Opcode, Stack.GetSecond(), Stack.GetTop(), Value))
#endif
			{
				return false;
			}
			Stack.MergeTopTwo(Value);
			break;
		}
		case EConditionOpcode::Abs:
		case EConditionOpcode::Clamp01:
			Stack.ReplaceTop(FConditionAvx2Ops::ApplyFloatUnary(Instruction.Opcode, Stack.GetTop()));
			break;
		case EConditionOpcode::And:
		case EConditionOpcode::Or:
		{
			Stack.MergeTopTwo(
				FConditionAvx2Ops::ApplyBoolBinary(Instruction.Opcode, Stack.GetSecond(), Stack.GetTop()));
			break;
		}
		case EConditionOpcode::Not:
			Stack.ReplaceTop(FConditionAvx2Ops::Not(Stack.GetTop()));
			break;
		case EConditionOpcode::EventSet:
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
			Stack.Push(TestEvents(Instruction, Inputs.Contexts));
#else
			Stack.Push(TestEvents(Instruction, Inputs));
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

NEXUSCONDITIONVM_AVX2_INLINE __m256i FConditionAvx2Interpreter::TestEvents(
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