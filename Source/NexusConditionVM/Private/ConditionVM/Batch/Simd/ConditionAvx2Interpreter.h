#pragma once

#include "ConditionVM/Batch/ConditionBatchPlatform.h"

#if NEXUSCONDITIONVM_HAS_AVX2
#include "ConditionAvx2Stack.h"
#include "ConditionVM/Batch/ConditionBatchPacket.h"
#include "ConditionVM/Batch/ConditionBatchStaging.h"
#include "ConditionVM/Bytecode/ConditionInstruction.h"
#include "ConditionVM/Data/Enums/ConditionOpcode.h"

#include <cstring>
#include <immintrin.h>

namespace Nexus::ConditionVM
{
struct FConditionInstruction;

class FConditionAvx2Interpreter
{
public:
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	explicit FConditionAvx2Interpreter(const FConditionBatchPacket::FMask FailedLanes) noexcept
		: ActiveLanes(FConditionBatchPacket::AllLanes ^ FailedLanes)
	{
	}
#endif

	[[nodiscard]] NEXUSCONDITIONVM_AVX2_TARGET FConditionBatchPacket::FMask Evaluate(
		std::span<const FConditionInstruction> Instructions, FConditionBatchPacket::FInputs Inputs,
		FConditionBatchPacket::FWords& OutWords) noexcept;

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_TARGET FConditionBatchPacket::FMask EvaluateUniform(
		std::span<const FConditionInstruction> Instructions, FConditionBatchPacket::FInputs Inputs,
		FConditionBatchPacket::FWords& OutWords) noexcept;
#endif

private:
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_ENTRY FConditionBatchPacket::FMask EvaluateDivergent(
		std::span<const FConditionInstruction> Instructions, FConditionBatchPacket::FInputs Inputs,
		FConditionBatchPacket::FWords& OutWords, FConditionInstructionIndex SplitIndex,
		FConditionBatchPacket::FMask TakenLanes) noexcept;
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_TARGET FConditionBatchPacket::FMask TakeConditionalBranch(
		const FConditionInstruction& Instruction, __m256i Conditions) const noexcept;
#endif

	template <typename TStack>
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_INLINE bool Step(
		const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs, TStack& Operands) noexcept;
#if NEXUSCONDITIONVM_BATCH_MODE == 2
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_TARGET bool StepFused(
		std::span<const FConditionInstruction> Group, FConditionBatchPacket::FInputs Inputs) noexcept;
	[[nodiscard]] NEXUSCONDITIONVM_AVX2_INLINE bool LoadFusedOperand(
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

	[[nodiscard]] NEXUSCONDITIONVM_AVX2_INLINE bool LoadBoardOperand(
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
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
		ActiveLanes &= ~FConditionBatchStaging::Load(Instruction, Inputs, Words, ActiveLanes);
		if (ActiveLanes == 0)
#else
		if (FConditionBatchStaging::Load(Instruction, Inputs, Words) != 0)
#endif
		{
			return false;
		}
		OutValue = LoadWords(Words);
		return true;
	}

	FConditionAvx2Stack Stack;
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	FConditionBatchPacket::FMask ActiveLanes;
#endif
};
}
#endif