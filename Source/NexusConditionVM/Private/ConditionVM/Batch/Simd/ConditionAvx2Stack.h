#pragma once

#include "ConditionVM/Batch/ConditionBatchPlatform.h"

#if NEXUSCONDITIONVM_HAS_AVX2
#include "ConditionVM/ConditionAbi.h"

#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <immintrin.h>

namespace Nexus::ConditionVM
{
class FConditionAvx2Stack
{
public:
	[[nodiscard]] bool HasOneValue() const noexcept { return Depth == 1; }

	[[nodiscard]] NEXUSCONDITIONVM_AVX2_INLINE __m256i Pop() noexcept
	{
		const __m256i Value = GetTop();
		--Depth;
#if NEXUSCONDITIONVM_BATCH_MODE == 2
		if (Depth != 0)
		{
			Top = Second;
		}
		if (Depth >= PairDepth)
		{
			Second = Spills[Depth - PairDepth];
		}
#endif
		return Value;
	}

	[[nodiscard]] NEXUSCONDITIONVM_AVX2_INLINE __m256i GetTop() const noexcept
	{
		NEXUS_CHECKF(Depth != 0, "Condition stack underflow");
#if NEXUSCONDITIONVM_BATCH_MODE == 2
		return Top;
#else
		return Values[Depth - 1];
#endif
	}

	[[nodiscard]] NEXUSCONDITIONVM_AVX2_INLINE __m256i GetSecond() const noexcept
	{
		NEXUS_CHECKF(Depth >= PairDepth, "Condition operation requires two stack values");
#if NEXUSCONDITIONVM_BATCH_MODE == 2
		return Second;
#else
		return Values[Depth - PairDepth];
#endif
	}

	NEXUSCONDITIONVM_AVX2_INLINE void Push(const __m256i Value) noexcept
	{
		NEXUS_CHECKF(Depth < FConditionAbi::MaxStackSlots, "Condition stack overflow");
#if NEXUSCONDITIONVM_BATCH_MODE == 2
		if (Depth >= PairDepth)
		{
			Spills[Depth - PairDepth] = Second;
		}
		if (Depth != 0)
		{
			Second = Top;
		}
		Top = Value;
#else
		Values[Depth] = Value;
#endif
		++Depth;
	}

	NEXUSCONDITIONVM_AVX2_INLINE void ReplaceTop(const __m256i Value) noexcept
	{
		NEXUS_CHECKF(Depth != 0, "Condition stack underflow");
#if NEXUSCONDITIONVM_BATCH_MODE == 2
		Top = Value;
#else
		Values[Depth - 1] = Value;
#endif
	}

	NEXUSCONDITIONVM_AVX2_INLINE void MergeTopTwo(const __m256i Value) noexcept
	{
		NEXUS_CHECKF(Depth >= PairDepth, "Condition operation requires two stack values");
		--Depth;
		ReplaceTop(Value);
#if NEXUSCONDITIONVM_BATCH_MODE == 2
		if (Depth >= PairDepth)
		{
			Second = Spills[Depth - PairDepth];
		}
#endif
	}

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	NEXUSCONDITIONVM_AVX2_INLINE void CopyActiveSlots(__m256i* const OutSlots) const noexcept
	{
		for (FConditionStackDepth Slot = 0; Slot + PairDepth < Depth; ++Slot)
		{
			OutSlots[Slot] = Spills[Slot];
		}
		if (Depth >= PairDepth)
		{
			OutSlots[Depth - PairDepth] = Second;
		}
		if (Depth != 0)
		{
			OutSlots[Depth - 1] = Top;
		}
	}
#endif

private:
	static constexpr FConditionStackDepth PairDepth = 2;

#if NEXUSCONDITIONVM_BATCH_MODE == 2
	// Indexed storage begins below the top pair, where deeper expressions still have the original depth limit.
	__m256i Top;
	__m256i Second;
	__m256i Spills[FConditionAbi::MaxStackSlots - PairDepth];
#else
	__m256i Values[FConditionAbi::MaxStackSlots];
#endif
	FConditionStackDepth Depth = 0;
};
}
#endif
