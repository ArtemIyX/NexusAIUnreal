#include "GoapActionFilter.h"

#include "Goap/Data/Structs/GoapAction.h"
#include "Goap/Data/Structs/GoapRequest.h"
#include "GoapInsights.h"

#include <algorithm>
#include <bit>

#if defined(_M_X64) || defined(__x86_64__)
#include <immintrin.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif
#endif

#if defined(_M_X64) || defined(__x86_64__)
#if defined(__clang__) || defined(__GNUC__)
#define NEXUSGOAP_AVX2 __attribute__((target("avx2"), noinline))
#elif defined(_MSC_VER)
#define NEXUSGOAP_AVX2 __declspec(noinline)
#endif
#endif
#ifndef NEXUSGOAP_AVX2
#define NEXUSGOAP_AVX2
#endif

namespace Nexus::GOAP
{
FGoapActionFilter::FGoapActionFilter(const std::span<const FGoapAction>& Actions) noexcept
	: ActionCount(Actions.size())
{
	NEXUSGOAP_CPU_SCOPE(NexusGOAP_PrepareFilter);
	for (std::size_t First = 0; First < ActionCount; First += BitsPerWord)
	{
		FGoapCondition Common{~FGoapFactMask{0}, ~FGoapFactMask{0}};
		const std::size_t End = std::min(ActionCount, First + BitsPerWord);
		for (std::size_t Index = First; Index < End; ++Index)
		{
			const FGoapCondition& Condition = Actions[Index].Precondition;
			RequiredTrue[Index] = Condition.RequiredTrue;
			CareMask[Index] = Condition.RequiredTrue | Condition.RequiredFalse;
			Common.RequiredTrue &= Condition.RequiredTrue;
			Common.RequiredFalse &= Condition.RequiredFalse;
		}
		CommonPreconditions[First / BitsPerWord] = Common;
	}
}

bool FGoapActionFilter::ShouldPrepare(const FGoapRequest& Request) noexcept
{
	constexpr std::size_t MinActions = 32;
	constexpr std::size_t MinDepth = 4;
	constexpr std::size_t MinNodes = 16;
	if (Request.Actions.size() < MinActions || Request.Limits.MaxDepth < MinDepth
		|| Request.Limits.NodeBudget < MinNodes)
	{
		return false;
	}
	static const bool bHasAvx2 = DetectAvx2();
	if (!bHasAvx2)
	{
		return false;
	}

	// Preparation pays off when the filter skips most actions. Dense matches favor the scalar scan.
	constexpr std::size_t SampleCount = 8;
	const std::size_t Stride = Request.Actions.size() / SampleCount;
	std::size_t MatchCount = 0;
	for (std::size_t Sample = 0; Sample < SampleCount; ++Sample)
	{
		const FGoapCondition& Condition = Request.Actions[Sample * Stride].Precondition;
		MatchCount += static_cast<std::size_t>((Request.InitialState & Condition.RequiredTrue) == Condition.RequiredTrue
											   && (Request.InitialState & Condition.RequiredFalse) == 0);
	}
	return MatchCount <= SampleCount / 2;
}

bool FGoapActionFilter::DetectAvx2() noexcept
{
#if defined(_M_X64) && defined(_MSC_VER)
	constexpr int MaxLeaf = 0;
	constexpr int FeatureLeaf = 1;
	constexpr int ExtendedFeatureLeaf = 7;
	constexpr std::size_t Eax = 0;
	constexpr std::size_t Ebx = 1;
	constexpr std::size_t Ecx = 2;
	constexpr int OsXSaveAndAvx = (1 << 27) | (1 << 28);
	constexpr unsigned int XmmYmmState = (1 << 1) | (1 << 2);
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
#elif defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
	return __builtin_cpu_supports("avx2") != 0;
#else
	return false;
#endif
}

NEXUSGOAP_AVX2 void FGoapActionFilter::CollectMatches(const FGoapFactMask State, FMatchWords& Matches) const noexcept
{
#if defined(_M_X64) || defined(__x86_64__)
	constexpr std::size_t Lanes = sizeof(__m256i) / sizeof(FGoapFactMask);
	const __m256i StateLanes = _mm256_set1_epi64x(std::bit_cast<std::int64_t>(State));
	const __m256i Zero = _mm256_setzero_si256();
#endif
	for (std::size_t First = 0; First < ActionCount; First += BitsPerWord)
	{
		const std::size_t End = std::min(ActionCount, First + BitsPerWord);
		std::size_t Index = First;
		FMatchWord& Word = Matches[First / BitsPerWord];
		Word = 0;
		const FGoapCondition& Common = CommonPreconditions[First / BitsPerWord];
		if ((State & Common.RequiredTrue) != Common.RequiredTrue || (State & Common.RequiredFalse) != 0)
		{
			continue;
		}
#if defined(_M_X64) || defined(__x86_64__)
		for (; Index + Lanes <= End; Index += Lanes)
		{
			const __m256i Required = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(&RequiredTrue[Index]));
			const __m256i Care = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(&CareMask[Index]));
			const __m256i Difference = _mm256_and_si256(_mm256_xor_si256(StateLanes, Required), Care);
			const __m256i Match = _mm256_cmpeq_epi64(Difference, Zero);
			Word |= static_cast<FMatchWord>(_mm256_movemask_pd(_mm256_castsi256_pd(Match))) << (Index - First);
		}
#endif
		for (; Index < End; ++Index)
		{
			const bool bMatches = ((State ^ RequiredTrue[Index]) & CareMask[Index]) == 0;
			Word |= static_cast<FMatchWord>(bMatches) << (Index - First);
		}
	}
}
}

#undef NEXUSGOAP_AVX2
