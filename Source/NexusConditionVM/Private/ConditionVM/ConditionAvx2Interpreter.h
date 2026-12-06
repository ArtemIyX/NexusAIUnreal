#pragma once

#include "ConditionBatchPlatform.h"

#if NEXUSCONDITIONVM_HAS_AVX2
#include "ConditionBatchPacket.h"
#include "ConditionVM/ConditionAbi.h"
#include "ConditionVM/Data/Enums/ConditionOpcode.h"

#include <cassert>
#include <immintrin.h>

namespace Nexus::ConditionVM
{
struct FConditionInstruction;

class FConditionAvx2Interpreter
{
public:
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_TARGET bool Evaluate(std::span<const FConditionInstruction> Instructions,
		FConditionBatchPacket::FInputs Inputs, FConditionBatchPacket::FWords& OutWords) noexcept;

private:
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_TARGET bool Step(
		const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs) noexcept;
#if NEXUSCONDITIONVM_BATCH_MODE == 2
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_TARGET bool StepFused(
		std::span<const FConditionInstruction> Group, FConditionBatchPacket::FInputs Inputs) noexcept;
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET bool LoadFusedOperand(
		const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs, __m256i& OutValue) noexcept;
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET __m256i FinishPair(
		std::span<const FConditionInstruction> Group, __m256i Left, __m256i Right) noexcept;
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_TARGET __m256i ApplyLogicalTail(
		EConditionOpcode Opcode, __m256i Value) noexcept;
#endif
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET __m256i LoadWords(
		const FConditionBatchPacket::FWords& Words) noexcept;
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET __m256i TestEvents(
		const FConditionInstruction& Instruction, FConditionBatchPacket::FContexts Contexts) noexcept;

	NEXUSCONDITIONVM_AVX2_TARGET void Push(const __m256i Value) noexcept
	{
		assert(Depth < FConditionAbi::MaxStackSlots);
		Stack[Depth] = Value;
		++Depth;
	}

	[[nodiscard]] NEXUSCONDITIONVM_AVX2_TARGET __m256i Pop() noexcept
	{
		assert(Depth != 0);
		--Depth;
		return Stack[Depth];
	}

	__m256i Stack[FConditionAbi::MaxStackSlots];
	FConditionStackDepth Depth = 0;
};
}
#endif
