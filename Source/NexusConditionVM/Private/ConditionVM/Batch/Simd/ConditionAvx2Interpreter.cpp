#include "ConditionAvx2Interpreter.h"

#if NEXUSCONDITIONVM_HAS_AVX2
#include "ConditionAvx2MaskedStack.h"
#include "ConditionAvx2Ops.h"
#include "ConditionVM/Batch/ConditionBatchBackend.h"
#include "ConditionVM/Batch/ConditionBatchBindings.h"
#include "ConditionVM/Bytecode/ConditionInstruction.h"
#include "ConditionVM/Data/Structs/ConditionContext.h"
#include "ConditionVM/ConditionVmInsights.h"

#include <array>
#include <bit>
#include "NexusRuntimeSupport/NexusDiagnostics.h"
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
	NEXUS_CHECKF(bIsBranchless, "Packet interpreter requires branchless bytecode");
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
			NEXUS_CHECKF(Stack.HasOneValue(), "Condition result requires one stack value");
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
		if (!Step(Instruction, Inputs, Stack))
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
			NEXUS_CHECKF(Stack.HasOneValue(), "Condition result requires one stack value");
			const __m256i Result = Stack.GetTop();
			std::memcpy(OutWords.data(), &Result, sizeof(Result));
			return FConditionBatchPacket::AllLanes ^ ActiveLanes;
		}
		if (Instruction.Opcode == EConditionOpcode::Jump)
		{
			Index = Instruction.Target;
			continue;
		}
		if (Instruction.Opcode == EConditionOpcode::JumpIfFalse || Instruction.Opcode == EConditionOpcode::JumpIfTrue)
		{
			const FConditionBatchPacket::FMask TakenLanes = TakeConditionalBranch(Instruction, Stack.Pop());
			if (TakenLanes != 0 && TakenLanes != ActiveLanes)
			{
				return EvaluateDivergent(Instructions, Inputs, OutWords, Index, TakenLanes);
			}
			Index = TakenLanes == ActiveLanes ? Instruction.Target : Index + 1;
			continue;
		}
		if (!Step(Instruction, Inputs, Stack))
		{
			return FConditionBatchPacket::AllLanes;
		}
		++Index;
	}
	return FConditionBatchPacket::AllLanes;
}

NEXUSCONDITIONVM_AVX2_ENTRY FConditionBatchPacket::FMask FConditionAvx2Interpreter::EvaluateDivergent(
	const std::span<const FConditionInstruction> Instructions, FConditionBatchPacket::FInputs Inputs,
	FConditionBatchPacket::FWords& OutWords, const FConditionInstructionIndex SplitIndex,
	const FConditionBatchPacket::FMask TakenLanes) noexcept
{
	using FMask = FConditionBatchPacket::FMask;
	// Forward-only edges guarantee that every predecessor contributes before its destination executes.
	std::array<FMask, FConditionAbi::MaxInstructions> Pending{};
	const FConditionInstructionIndex First = SplitIndex + 1;
	Pending[Instructions[SplitIndex].Target] = TakenLanes;
	Pending[First] = ActiveLanes ^ TakenLanes;
	FConditionAvx2MaskedStack MaskedStack(ActiveLanes);
	Stack.CopyActiveSlots(MaskedStack.GetSlots());

	for (FConditionInstructionIndex Index = First; Index < Instructions.size(); ++Index)
	{
		ActiveLanes = Pending[Index];
		if (ActiveLanes == 0)
		{
			continue;
		}
		const FConditionInstruction& Instruction = Instructions[Index];
		MaskedStack.SetDepth(Instruction.EntryDepth);
		const FConditionInstructionIndex Next = Index + 1;
		switch (Instruction.Opcode)
		{
			case EConditionOpcode::Return:
			{
				NEXUS_CHECKF(Instruction.EntryDepth == 1, "Condition return requires one stack value");
				const __m256i Result = MaskedStack.GetTop();
				std::memcpy(OutWords.data(), &Result, sizeof(Result));
				return FConditionBatchPacket::AllLanes ^ ActiveLanes;
			}
			case EConditionOpcode::Jump:
				Pending[Instruction.Target] |= ActiveLanes;
				break;
			case EConditionOpcode::JumpIfFalse:
			case EConditionOpcode::JumpIfTrue:
			{
				const FMask Taken = TakeConditionalBranch(Instruction, MaskedStack.Pop());
				Pending[Instruction.Target] |= Taken;
				Pending[Next] |= ActiveLanes ^ Taken;
				break;
			}
			default:
				if (Step(Instruction, Inputs, MaskedStack))
				{
					Pending[Next] |= ActiveLanes;
				}
				break;
		}
	}
	return FConditionBatchPacket::AllLanes;
}

NEXUSCONDITIONVM_AVX2_TARGET FConditionBatchPacket::FMask FConditionAvx2Interpreter::TakeConditionalBranch(
	const FConditionInstruction& Instruction, const __m256i Conditions) const noexcept
{
	const FConditionBatchPacket::FMask TrueLanes = FConditionAvx2Ops::ExtractLaneMask(Conditions) & ActiveLanes;
	return Instruction.Opcode == EConditionOpcode::JumpIfTrue ? TrueLanes : ActiveLanes ^ TrueLanes;
}
#endif

template <typename TStack>
NEXUSCONDITIONVM_AVX2_INLINE bool FConditionAvx2Interpreter::Step(
	const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs, TStack& Operands) noexcept
{
	switch (Instruction.Opcode)
	{
		case EConditionOpcode::PushBool:
			Operands.Push(_mm256_set1_epi32(Instruction.Immediate != 0 ? FConditionAvx2Ops::TrueMask : 0));
			break;
		case EConditionOpcode::PushInt32:
		case EConditionOpcode::PushFloat32:
			Operands.Push(_mm256_set1_epi32(std::bit_cast<std::int32_t>(Instruction.Immediate)));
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
			Operands.Push(Value);
			break;
		}
		case EConditionOpcode::CompareLess:
		case EConditionOpcode::CompareLessEqual:
		case EConditionOpcode::CompareGreater:
		case EConditionOpcode::CompareGreaterEqual:
		case EConditionOpcode::CompareEqual:
		case EConditionOpcode::CompareNotEqual:
		{
			Operands.MergeTopTwo(FConditionAvx2Ops::Compare(
				Instruction.Opcode, Instruction.ComparisonType, Operands.GetSecond(), Operands.GetTop()));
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
				Instruction.Opcode, Operands.GetSecond(), Operands.GetTop(), Value, ActiveLanes);
			if (ActiveLanes == 0)
#else
			if (!FConditionAvx2Ops::ApplyFloatBinary(
					Instruction.Opcode, Operands.GetSecond(), Operands.GetTop(), Value))
#endif
			{
				return false;
			}
			Operands.MergeTopTwo(Value);
			break;
		}
		case EConditionOpcode::Abs:
		case EConditionOpcode::Clamp01:
			Operands.ReplaceTop(FConditionAvx2Ops::ApplyFloatUnary(Instruction.Opcode, Operands.GetTop()));
			break;
		case EConditionOpcode::And:
		case EConditionOpcode::Or:
		{
			Operands.MergeTopTwo(
				FConditionAvx2Ops::ApplyBoolBinary(Instruction.Opcode, Operands.GetSecond(), Operands.GetTop()));
			break;
		}
		case EConditionOpcode::Not:
			Operands.ReplaceTop(FConditionAvx2Ops::Not(Operands.GetTop()));
			break;
		case EConditionOpcode::EventSet:
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
			Operands.Push(TestEvents(Instruction, Inputs.Contexts));
#else
			Operands.Push(TestEvents(Instruction, Inputs));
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