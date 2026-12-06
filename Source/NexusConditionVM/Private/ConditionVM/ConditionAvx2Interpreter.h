#pragma once

#include "ConditionBatchPlatform.h"

#if NEXUSCONDITIONVM_HAS_AVX2
#include "ConditionAvx2Stack.h"
#include "ConditionBatchPacket.h"
#include "ConditionBatchStaging.h"
#include "ConditionInstruction.h"
#include "ConditionVM/Data/Enums/ConditionOpcode.h"

#include <cstring>
#include <immintrin.h>

namespace Nexus::ConditionVM
{
struct FConditionInstruction;

class FConditionAvx2Interpreter
{
public:
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_TARGET bool Evaluate(std::span<const FConditionInstruction> Instructions,
		FConditionBatchPacket::FInputs Inputs, FConditionBatchPacket::FWords& OutWords) noexcept;

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_TARGET bool EvaluateUniform(std::span<const FConditionInstruction> Instructions,
		FConditionBatchPacket::FInputs Inputs, FConditionBatchPacket::FWords& OutWords) noexcept;
#endif

private:
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_INLINE bool Step(
		const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs) noexcept;
#if NEXUSCONDITIONVM_BATCH_MODE == 2
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_TARGET bool StepFused(
		std::span<const FConditionInstruction> Group, FConditionBatchPacket::FInputs Inputs) noexcept;
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_INLINE bool LoadFusedOperand(
		const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs, __m256i& OutValue) noexcept;
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_INLINE __m256i FinishPair(
		std::span<const FConditionInstruction> Group, __m256i Left, __m256i Right) noexcept;
	NEXUSCONDITIONVM_AVX2_INLINE void ApplyLogicalTail(EConditionOpcode Opcode, __m256i Value) noexcept;
#endif
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_INLINE __m256i TestEvents(
		const FConditionInstruction& Instruction, FConditionBatchPacket::FContexts Contexts) noexcept;

	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_INLINE __m256i LoadWords(
		const FConditionBatchPacket::FWords& Words) noexcept
	{
		__m256i Value;
		static_assert(sizeof(Value) == sizeof(Words));
		std::memcpy(&Value, Words.data(), sizeof(Value));
		return Value;
	}

	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_INLINE bool LoadBoardOperand(
		const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs, __m256i& OutValue) noexcept
	{
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
		if (Inputs.ColumnWords != nullptr)
		{
			const std::uint32_t* const Words = Inputs.ColumnWords + Instruction.Column * Inputs.ColumnStride;
			std::memcpy(&OutValue, Words, sizeof(OutValue));
			return true;
		}
#endif
		FConditionBatchPacket::FWords Words;
		if (!FConditionBatchStaging::Load(Instruction, Inputs, Words))
		{
			return false;
		}
		OutValue = LoadWords(Words);
		return true;
	}

	FConditionAvx2Stack Stack;
};
}
#endif
