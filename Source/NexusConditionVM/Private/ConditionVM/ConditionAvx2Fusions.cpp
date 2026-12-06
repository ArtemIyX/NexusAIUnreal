#include "ConditionAvx2Interpreter.h"

#if NEXUSCONDITIONVM_HAS_AVX2 && NEXUSCONDITIONVM_BATCH_MODE == 2
#include "ConditionAvx2Ops.h"
#include "ConditionBatchStaging.h"
#include "ConditionInstruction.h"

#include <bit>
#include <cassert>
#include <cstdint>

namespace Nexus::ConditionVM
{
NEXUSCONDITIONVM_AVX2_TARGET bool FConditionAvx2Interpreter::StepFused(
	const std::span<const FConditionInstruction> Group, FConditionBatchPacket::FInputs Inputs) noexcept
{
	__m256i Left;
	if (!LoadFusedOperand(Group[0], Inputs, Left))
	{
		return false;
	}
	if (Group.front().BatchFusion == EConditionBatchFusion::BoolLoadLogic)
	{
		Push(ApplyLogicalTail(Group[1].Opcode, Left));
		return true;
	}

	__m256i Right;
	if (!LoadFusedOperand(Group[1], Inputs, Right))
	{
		return false;
	}
	__m256i Value = FinishPair(Group, Left, Right);
	if (Group.size() == 4)
	{
		Value = ApplyLogicalTail(Group[3].Opcode, Value);
	}
	Push(Value);
	return true;
}

NEXUSCONDITIONVM_AVX2_TARGET bool FConditionAvx2Interpreter::LoadFusedOperand(
	const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs, __m256i& OutValue) noexcept
{
	if (Instruction.Opcode == EConditionOpcode::PushBool)
	{
		OutValue = _mm256_set1_epi32(Instruction.Immediate != 0 ? FConditionAvx2Ops::TrueMask : 0);
		return true;
	}
	if (Instruction.Opcode == EConditionOpcode::PushInt32 || Instruction.Opcode == EConditionOpcode::PushFloat32)
	{
		OutValue = _mm256_set1_epi32(std::bit_cast<std::int32_t>(Instruction.Immediate));
		return true;
	}
	FConditionBatchPacket::FWords Words;
	if (!FConditionBatchStaging::Load(Instruction, Inputs, Words))
	{
		return false;
	}
	OutValue = LoadWords(Words);
	return true;
}

NEXUSCONDITIONVM_AVX2_TARGET __m256i FConditionAvx2Interpreter::FinishPair(
	const std::span<const FConditionInstruction> Group, const __m256i Left, const __m256i Right) noexcept
{
	const EConditionOpcode Opcode = Group[2].Opcode;
	switch (Group.front().BatchFusion)
	{
		case EConditionBatchFusion::BoolPairLogic:
			return FConditionAvx2Ops::ApplyBoolBinary(Opcode, Left, Right);
		case EConditionBatchFusion::BoolPairCompare:
		case EConditionBatchFusion::Int32PairCompare:
			return FConditionAvx2Ops::CompareInteger(Opcode, Left, Right);
		case EConditionBatchFusion::Float32PairCompare:
			return FConditionAvx2Ops::CompareFloat(Opcode, _mm256_castsi256_ps(Left), _mm256_castsi256_ps(Right));
		case EConditionBatchFusion::BoolLoadLogic:
		case EConditionBatchFusion::None:
			break;
	}
	assert(false);
	return _mm256_setzero_si256();
}

NEXUSCONDITIONVM_AVX2_TARGET __m256i FConditionAvx2Interpreter::ApplyLogicalTail(
	const EConditionOpcode Opcode, const __m256i Value) noexcept
{
	if (Opcode == EConditionOpcode::Not)
	{
		return FConditionAvx2Ops::Not(Value);
	}
	const __m256i Left = Pop();
	return FConditionAvx2Ops::ApplyBoolBinary(Opcode, Left, Value);
}
}
#endif
