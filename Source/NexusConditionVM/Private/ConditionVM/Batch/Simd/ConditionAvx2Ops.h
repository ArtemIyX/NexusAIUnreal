#pragma once

#include "ConditionVM/Batch/ConditionBatchPlatform.h"

#if NEXUSCONDITIONVM_HAS_AVX2
#include "ConditionVM/Batch/ConditionBatchPacket.h"
#include "ConditionVM/Bytecode/ConditionValueType.h"
#include "ConditionVM/Data/Enums/ConditionOpcode.h"

#include <immintrin.h>

namespace Nexus::ConditionVM
{
class FConditionAvx2Ops
{
public:
	static constexpr int TrueMask = -1;

	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_INLINE __m256i Not(const __m256i Bits) noexcept
	{
		return _mm256_xor_si256(Bits, _mm256_set1_epi32(TrueMask));
	}

	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET __m256i Compare(
		EConditionOpcode Opcode, EConditionValueType Type, __m256i Left, __m256i Right) noexcept;
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET __m256i ExpandLaneMask(
		FConditionBatchPacket::FMask Mask) noexcept;
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET FConditionBatchPacket::FMask ExtractLaneMask(
		const __m256i Bits) noexcept
	{
		return static_cast<FConditionBatchPacket::FMask>(_mm256_movemask_ps(_mm256_castsi256_ps(Bits)));
	}
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET FConditionBatchPacket::FMask ApplyFloatBinary(
		EConditionOpcode Opcode, __m256i LeftBits, __m256i RightBits, __m256i& OutBits,
		FConditionBatchPacket::FMask ActiveLanes) noexcept;
#else
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET bool ApplyFloatBinary(
		EConditionOpcode Opcode, __m256i LeftBits, __m256i RightBits, __m256i& OutBits) noexcept;
#endif
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET __m256i ApplyFloatUnary(
		EConditionOpcode Opcode, __m256i Bits) noexcept;

	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_INLINE __m256i ApplyBoolBinary(
		const EConditionOpcode Opcode, const __m256i Left, const __m256i Right) noexcept
	{
		return Opcode == EConditionOpcode::And ? _mm256_and_si256(Left, Right) : _mm256_or_si256(Left, Right);
	}

private:
	friend class FConditionAvx2Interpreter;

	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET __m256i CompareInteger(
		EConditionOpcode Opcode, __m256i Left, __m256i Right) noexcept;
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET __m256i CompareFloat(
		EConditionOpcode Opcode, __m256 Left, __m256 Right) noexcept;
	[[nodiscard]] static NEXUSCONDITIONVM_AVX2_TARGET __m256 ComputeFloatBinary(
		EConditionOpcode Opcode, __m256 Left, __m256 Right) noexcept;
};
}
#endif
