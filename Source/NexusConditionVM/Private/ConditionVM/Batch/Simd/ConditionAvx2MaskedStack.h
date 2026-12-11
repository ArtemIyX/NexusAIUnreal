#pragma once

#include "ConditionVM/Batch/ConditionBatchPlatform.h"

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
#include "ConditionAvx2Ops.h"
#include "ConditionVM/Batch/ConditionBatchPacket.h"
#include "ConditionVM/ConditionAbi.h"

#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <immintrin.h>

namespace Nexus::ConditionVM
{
class FConditionAvx2MaskedStack
{
public:
	explicit FConditionAvx2MaskedStack(const FConditionBatchPacket::FMask& InActiveLanes) noexcept
		: ActiveLanes(InActiveLanes)
	{
	}

	[[nodiscard]] __m256i* GetSlots() noexcept { return Slots; }

	void SetDepth(const FConditionStackDepth NewDepth) noexcept { Depth = NewDepth; }

	[[nodiscard]] NEXUSCONDITIONVM_AVX2_INLINE __m256i GetTop() const noexcept
	{
		NEXUS_CHECKF(Depth != 0, "Condition stack underflow");
		return Read(Depth - 1);
	}

	[[nodiscard]] NEXUSCONDITIONVM_AVX2_INLINE __m256i GetSecond() const noexcept
	{
		NEXUS_CHECKF(Depth >= PairDepth, "Condition operation requires two stack values");
		return Read(Depth - PairDepth);
	}

	[[nodiscard]] NEXUSCONDITIONVM_AVX2_INLINE __m256i Pop() noexcept
	{
		const __m256i Value = GetTop();
		--Depth;
		return Value;
	}

	NEXUSCONDITIONVM_AVX2_INLINE void Push(const __m256i Value) noexcept
	{
		NEXUS_CHECKF(Depth < FConditionAbi::MaxStackSlots, "Condition stack overflow");
		Write(Depth, Value);
		++Depth;
	}

	NEXUSCONDITIONVM_AVX2_INLINE void ReplaceTop(const __m256i Value) noexcept
	{
		NEXUS_CHECKF(Depth != 0, "Condition stack underflow");
		Write(Depth - 1, Value);
	}

	NEXUSCONDITIONVM_AVX2_INLINE void MergeTopTwo(const __m256i Value) noexcept
	{
		NEXUS_CHECKF(Depth >= PairDepth, "Condition operation requires two stack values");
		--Depth;
		ReplaceTop(Value);
	}

private:
	static constexpr FConditionStackDepth PairDepth = 2;

	[[nodiscard]] NEXUSCONDITIONVM_AVX2_INLINE __m256i Read(const FConditionStackDepth Slot) const noexcept
	{
		return _mm256_and_si256(Slots[Slot], FConditionAvx2Ops::ExpandLaneMask(ActiveLanes));
	}

	NEXUSCONDITIONVM_AVX2_INLINE void Write(const FConditionStackDepth Slot, const __m256i Value) noexcept
	{
		Slots[Slot] = _mm256_blendv_epi8(Slots[Slot], Value, FConditionAvx2Ops::ExpandLaneMask(ActiveLanes));
	}

	const FConditionBatchPacket::FMask& ActiveLanes;
	// Blending reads the complete slot, including lanes with no value at the split.
	__m256i Slots[FConditionAbi::MaxStackSlots]{};
	FConditionStackDepth Depth = 0;
};
}
#endif
