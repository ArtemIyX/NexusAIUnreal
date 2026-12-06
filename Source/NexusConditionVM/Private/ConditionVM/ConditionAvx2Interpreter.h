#pragma once

#include "ConditionBatchPlatform.h"

#if NEXUSCONDITIONVM_HAS_AVX2
#include "ConditionBatchPacket.h"
#include "ConditionVM/ConditionAbi.h"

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
