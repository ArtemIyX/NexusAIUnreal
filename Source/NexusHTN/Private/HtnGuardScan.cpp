#include "HtnGuardScan.h"
#include "HtnInsights.h"
#include "Data/Structs/HtnGuardRange.h"

#include <bit>
#include <cstdint>

#ifndef NEXUSHTN_GUARD_MODE
#define NEXUSHTN_GUARD_MODE 2
#endif

#ifndef NEXUSHTN_GUARD_AVX2_MIN
#define NEXUSHTN_GUARD_AVX2_MIN 16
#endif

#if (defined(_M_X64) || defined(__x86_64__)) && NEXUSHTN_GUARD_MODE != 0
#define NEXUSHTN_HAS_AVX2_GUARDS 1
#include <immintrin.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif
#if defined(__clang__) || defined(__GNUC__)
#define NEXUSHTN_TARGET_AVX2 __attribute__((target("avx2"), noinline))
#else
#define NEXUSHTN_TARGET_AVX2 __declspec(noinline)
#endif
#else
#define NEXUSHTN_HAS_AVX2_GUARDS 0
#endif

namespace Nexus::HTN
{
static_assert(NEXUSHTN_GUARD_MODE >= 0 && NEXUSHTN_GUARD_MODE <= 2);
static_assert(NEXUSHTN_GUARD_AVX2_MIN >= FHtnGuardScan::VectorWidth);

FHtnIndex FHtnGuardScan::FindFirst(
	const FHtnGuardRange& Range, const FHtnFactMask Facts, [[maybe_unused]] const bool bHasAvx2) noexcept
{
#if NEXUSHTN_HAS_AVX2_GUARDS
	constexpr FHtnIndex MinAvx2Guards = NEXUSHTN_GUARD_MODE == 1 ? VectorWidth : NEXUSHTN_GUARD_AVX2_MIN;
	if (Range.Count >= MinAvx2Guards && bHasAvx2)
	{
		return FindFirstAvx2(Range, Facts);
	}
#endif
	return FindFirstScalar(Range, Facts, 0);
}

FHtnIndex FHtnGuardScan::FindFirstScalar(
	const FHtnGuardRange& Range, const FHtnFactMask Facts, const FHtnIndex First) noexcept
{
	NEXUSHTN_CPU_DETAIL_SCOPE(NexusHTN_PackedScalar);

	for (FHtnIndex Index = First; Index < Range.Count; ++Index)
	{
		if ((Facts & Range.Care[Index]) == Range.Expected[Index])
		{
			return Index;
		}
	}
	return Range.Count;
}

bool FHtnGuardScan::CanUseAvx2() noexcept
{
#if NEXUSHTN_HAS_AVX2_GUARDS
	static const bool bHasAvx2 = DetectAvx2();
	return bHasAvx2;
#else
	return false;
#endif
}

#if NEXUSHTN_HAS_AVX2_GUARDS
NEXUSHTN_TARGET_AVX2 FHtnIndex FHtnGuardScan::FindFirstAvx2(
	const FHtnGuardRange& Range, const FHtnFactMask Facts) noexcept
{
	NEXUSHTN_CPU_DETAIL_SCOPE(NexusHTN_AVX2);

	const __m256i Snapshot = _mm256_set1_epi64x(std::bit_cast<std::int64_t>(Facts));
	FHtnIndex Index = 0;
	for (; Range.Count - Index >= VectorWidth; Index += VectorWidth)
	{
		const __m256i Care = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(Range.Care + Index));
		const __m256i Expected = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(Range.Expected + Index));
		const __m256i Matches = _mm256_cmpeq_epi64(_mm256_and_si256(Snapshot, Care), Expected);
		const unsigned Selected = static_cast<unsigned>(_mm256_movemask_pd(_mm256_castsi256_pd(Matches)));
		if (Selected != 0)
		{
			return Index + static_cast<FHtnIndex>(std::countr_zero(Selected));
		}
	}
	return FindFirstScalar(Range, Facts, Index);
}

bool FHtnGuardScan::DetectAvx2() noexcept
{
#if defined(_MSC_VER)
	constexpr int MaxLeaf = 0;
	constexpr int FeatureLeaf = 1;
	constexpr int ExtendedFeatureLeaf = 7;
	constexpr std::size_t Eax = 0;
	constexpr std::size_t Ebx = 1;
	constexpr std::size_t Ecx = 2;
	constexpr int OsXSaveAndAvx = (1 << 27) | (1 << 28);
	constexpr unsigned XmmYmmState = (1U << 1) | (1U << 2);
	constexpr int Avx2 = 1 << 5;
	int Registers[4]{};
	__cpuid(Registers, MaxLeaf);
	if (Registers[Eax] < ExtendedFeatureLeaf)
	{
		return false;
	}
	__cpuid(Registers, FeatureLeaf);
	if ((Registers[Ecx] & OsXSaveAndAvx) != OsXSaveAndAvx || (_xgetbv(0) & XmmYmmState) != XmmYmmState)
	{
		return false;
	}
	__cpuidex(Registers, ExtendedFeatureLeaf, 0);
	return (Registers[Ebx] & Avx2) != 0;
#else
	return __builtin_cpu_supports("avx2") != 0;
#endif
}
#endif
}

#undef NEXUSHTN_HAS_AVX2_GUARDS
#undef NEXUSHTN_TARGET_AVX2
