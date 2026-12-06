#include "BlackboardBatchReader.h"
#include "BlackboardEncoding.h"

#if (defined(_M_X64) || defined(__x86_64__)) && !defined(NEXUSBLACKBOARD_FORCE_SCALAR_BATCH)
#define NEXUSBLACKBOARD_BATCH_AVX2 1
#include <immintrin.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif
#if defined(__clang__) || defined(__GNUC__)
#define NEXUSBLACKBOARD_BATCH_TARGET __attribute__((target("avx2"), noinline))
#else
#define NEXUSBLACKBOARD_BATCH_TARGET __declspec(noinline)
#endif
#else
#define NEXUSBLACKBOARD_BATCH_AVX2 0
#endif

namespace Nexus::Blackboard
{
void FBlackboardBatchReader::Read(
	const std::byte* const First, const std::size_t Stride, const std::span<std::int32_t> Output) noexcept
{
	std::size_t Index = 0;
#if NEXUSBLACKBOARD_BATCH_AVX2
	if (Output.size() >= MinimumVectorCount)
	{
		static const bool bHasAvx2 = DetectAvx2();
		if (bHasAvx2)
		{
			Index = ReadAvx2(First, Stride, Output);
		}
	}
#endif
	for (; Index < Output.size(); ++Index)
	{
		Output[Index] = FBlackboardEncoding::LoadInt32(First + Index * Stride);
	}
}

#if NEXUSBLACKBOARD_BATCH_AVX2
NEXUSBLACKBOARD_BATCH_TARGET std::size_t FBlackboardBatchReader::ReadAvx2(
	const std::byte* const First, const std::size_t Stride, const std::span<std::int32_t> Output) noexcept
{
	// Rebase each gather so even pools larger than the instruction's signed index range work.
	const int Step = static_cast<int>(Stride);
	const __m256i Offsets = _mm256_mullo_epi32(_mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7), _mm256_set1_epi32(Step));
	const std::size_t VectorCount = Output.size() - Output.size() % VectorWidth;
	std::int32_t* const Destination = Output.data();
	// Dispatch guarantees two full vectors, so a minimum-size batch can skip the loop.
	const __m256i FirstValues = _mm256_i32gather_epi32(reinterpret_cast<const int*>(First), Offsets, 1);
	const __m256i SecondValues =
		_mm256_i32gather_epi32(reinterpret_cast<const int*>(First + VectorWidth * Stride), Offsets, 1);
	_mm256_storeu_si256(reinterpret_cast<__m256i*>(Destination), FirstValues);
	_mm256_storeu_si256(reinterpret_cast<__m256i*>(Destination + VectorWidth), SecondValues);

	for (std::size_t Index = MinimumVectorCount; Index < VectorCount; Index += VectorWidth)
	{
		const int* const Base = reinterpret_cast<const int*>(First + Index * Stride);
		const __m256i Gathered = _mm256_i32gather_epi32(Base, Offsets, 1);
		_mm256_storeu_si256(reinterpret_cast<__m256i*>(Destination + Index), Gathered);
	}
	return VectorCount;
}

bool FBlackboardBatchReader::DetectAvx2() noexcept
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

#undef NEXUSBLACKBOARD_BATCH_AVX2
#undef NEXUSBLACKBOARD_BATCH_TARGET
