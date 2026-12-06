#include "Hfsm/HfsmReadyFilter.h"

#include "HfsmInsights.h"

#if (defined(_M_X64) || defined(__x86_64__)) && !defined(NEXUSHFSM_DISABLE_SIMD)
#define NEXUSHFSM_HAS_AVX2_KERNEL 1
#include <immintrin.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif
#if defined(__clang__) || defined(__GNUC__)
#define NEXUSHFSM_AVX2_TARGET __attribute__((target("avx2"), noinline))
#else
#define NEXUSHFSM_AVX2_TARGET __declspec(noinline)
#endif
#else
#define NEXUSHFSM_HAS_AVX2_KERNEL 0
#endif

namespace Nexus::HFSM
{
std::optional<FHfsmReadyMask> FHfsmReadyFilter::GetReadyMask(const FHfsmReadinessBatch& Batch) noexcept
{
	NEXUSHFSM_CPU_SCOPE(NexusHFSM_ReadyFilter);
	const std::size_t Count = Batch.Events.size();
	if (Count != Batch.EventInterests.size() || Count > MaxAgents)
	{
		return std::nullopt;
	}

	const FHfsmReadyMask ValidBits = Count == MaxAgents ? ~FHfsmReadyMask{0} : (FHfsmReadyMask{1} << Count) - 1;
	const FHfsmReadyMask MustStep = Batch.MustStep & ValidBits;
	if (MustStep == ValidBits)
	{
		return MustStep;
	}

#if NEXUSHFSM_HAS_AVX2_KERNEL
	constexpr std::size_t MinAvx2Agents = 8;
	if (Count >= MinAvx2Agents)
	{
		static const bool bHasAvx2 = DetectAvx2();
		if (bHasAvx2)
		{
			NEXUSHFSM_CPU_DETAIL_SCOPE(NexusHFSM_ReadyAvx2);
			return MustStep | MatchEventsAvx2(Batch);
		}
	}
#endif
	NEXUSHFSM_CPU_DETAIL_SCOPE(NexusHFSM_ReadyScalar);
	return MustStep | MatchEventsScalar(Batch, 0);
}

FHfsmReadyMask FHfsmReadyFilter::MatchEventsScalar(const FHfsmReadinessBatch& Batch, const std::size_t First) noexcept
{
	FHfsmReadyMask Matches = 0;
	for (std::size_t Index = First; Index < Batch.Events.size(); ++Index)
	{
		const bool bMatches = (Batch.Events[Index] & Batch.EventInterests[Index]) != 0;
		Matches |= static_cast<FHfsmReadyMask>(bMatches) << Index;
	}
	return Matches;
}

#if NEXUSHFSM_HAS_AVX2_KERNEL
NEXUSHFSM_AVX2_TARGET FHfsmReadyMask FHfsmReadyFilter::MatchEventsAvx2(const FHfsmReadinessBatch& Batch) noexcept
{
	constexpr std::size_t LaneCount = sizeof(__m256i) / sizeof(FHfsmEventMask);
	constexpr unsigned FullLanes = (1U << LaneCount) - 1;
	const __m256i Zero = _mm256_setzero_si256();
	FHfsmReadyMask Matches = 0;
	std::size_t Index = 0;
	for (; Index + LaneCount <= Batch.Events.size(); Index += LaneCount)
	{
		const __m256i Events = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(Batch.Events.data() + Index));
		const __m256i Interests =
			_mm256_loadu_si256(reinterpret_cast<const __m256i*>(Batch.EventInterests.data() + Index));
		const __m256i NoMatch = _mm256_cmpeq_epi64(_mm256_and_si256(Events, Interests), Zero);
		const unsigned Match = FullLanes ^ static_cast<unsigned>(_mm256_movemask_pd(_mm256_castsi256_pd(NoMatch)));
		Matches |= static_cast<FHfsmReadyMask>(Match) << Index;
	}
	return Matches | MatchEventsScalar(Batch, Index);
}

bool FHfsmReadyFilter::DetectAvx2() noexcept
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

#undef NEXUSHFSM_HAS_AVX2_KERNEL
#undef NEXUSHFSM_AVX2_TARGET
