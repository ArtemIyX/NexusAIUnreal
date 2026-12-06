#include "ReservationOwnerSimd.h"

#include "ReservationOwnerBucket.h"
#include "Reservations/Data/Structs/ReservationOwner.h"

#include <bit>
#include <cstdint>

#if defined(_M_X64) || defined(__x86_64__)
#define NEXUSRESERVATIONS_OWNER_X64 1
#include <immintrin.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif
#if defined(__clang__) || defined(__GNUC__)
#define NEXUSRESERVATIONS_OWNER_AVX2 __attribute__((target("avx2"), noinline))
#define NEXUSRESERVATIONS_OWNER_AVX512 __attribute__((target("avx512f"), noinline))
#else
#define NEXUSRESERVATIONS_OWNER_AVX2 __declspec(noinline)
#define NEXUSRESERVATIONS_OWNER_AVX512 __declspec(noinline)
#endif
#else
#define NEXUSRESERVATIONS_OWNER_X64 0
#define NEXUSRESERVATIONS_OWNER_AVX2
#define NEXUSRESERVATIONS_OWNER_AVX512
#endif

namespace Nexus::Reservations
{
unsigned FReservationOwnerSimd::DetectFeatures() noexcept
{
#if NEXUSRESERVATIONS_OWNER_X64 && defined(_MSC_VER)
	constexpr int MaxLeaf = 0;
	constexpr int FeatureLeaf = 1;
	constexpr int ExtendedLeaf = 7;
	constexpr int Eax = 0;
	constexpr int Ebx = 1;
	constexpr int Ecx = 2;
	constexpr int OsXSaveAvx = (1 << 27) | (1 << 28);
	constexpr int Avx2Bit = 1 << 5;
	constexpr int Avx512FBit = 1 << 16;
	constexpr std::uint64_t Ymm = (1ULL << 1) | (1ULL << 2);
	constexpr std::uint64_t Zmm = Ymm | (1ULL << 5) | (1ULL << 6) | (1ULL << 7);
	int Registers[4]{};
	__cpuid(Registers, MaxLeaf);
	if (Registers[Eax] < ExtendedLeaf)
	{
		return 0;
	}
	__cpuid(Registers, FeatureLeaf);
	if ((Registers[Ecx] & OsXSaveAvx) != OsXSaveAvx)
	{
		return 0;
	}
	const std::uint64_t ExtendedState = _xgetbv(0);
	__cpuidex(Registers, ExtendedLeaf, 0);
	const bool bHasAvx2 = (Registers[Ebx] & Avx2Bit) != 0 && (ExtendedState & Ymm) == Ymm;
	const bool bHasAvx512 = (Registers[Ebx] & Avx512FBit) != 0 && (ExtendedState & Zmm) == Zmm;
	return (bHasAvx2 ? Avx2 : 0U) | (bHasAvx512 ? Avx512 : 0U);
#elif NEXUSRESERVATIONS_OWNER_X64 && (defined(__clang__) || defined(__GNUC__))
	return (__builtin_cpu_supports("avx2") ? Avx2 : 0U) | (__builtin_cpu_supports("avx512f") ? Avx512 : 0U);
#else
	return 0;
#endif
}

bool FReservationOwnerSimd::HasAvx2() noexcept
{
	static const unsigned Features = DetectFeatures();
	return (Features & Avx2) != 0;
}

bool FReservationOwnerSimd::HasAvx512() noexcept
{
	static const unsigned Features = DetectFeatures();
	return (Features & Avx512) != 0;
}

NEXUSRESERVATIONS_OWNER_AVX2 bool FReservationOwnerSimd::MatchAvx2(
	const FReservationOwnerBucket& Bucket, const FReservationOwner& Owner) noexcept
{
#if NEXUSRESERVATIONS_OWNER_X64
	constexpr std::size_t Width = 4;
	const __m256i Id = _mm256_set1_epi64x(std::bit_cast<std::int64_t>(Owner.Id));
	const __m128i Generation = _mm_set1_epi32(std::bit_cast<std::int32_t>(Owner.Generation));
	for (std::size_t First = 0; First < Bucket.Count; First += Width)
	{
		const __m256i Ids = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(Bucket.Ids.data() + First));
		const __m128i Generations =
			_mm_loadu_si128(reinterpret_cast<const __m128i*>(Bucket.Generations.data() + First));
		const int IdMask = _mm256_movemask_pd(_mm256_castsi256_pd(_mm256_cmpeq_epi64(Ids, Id)));
		const int GenerationMask = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(Generations, Generation)));
		if ((IdMask & GenerationMask) != 0)
		{
			return true;
		}
	}
#else
	static_cast<void>(Bucket);
	static_cast<void>(Owner);
#endif
	return false;
}

NEXUSRESERVATIONS_OWNER_AVX512 bool FReservationOwnerSimd::MatchAvx512(
	const FReservationOwnerBucket& Bucket, const FReservationOwner& Owner) noexcept
{
#if NEXUSRESERVATIONS_OWNER_X64
	const __m512i Id = _mm512_set1_epi64(std::bit_cast<std::int64_t>(Owner.Id));
	const __m512i Generation = _mm512_set1_epi64(Owner.Generation);
	const __m512i Ids = _mm512_loadu_si512(Bucket.Ids.data());
	const __m256i PackedGenerations = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(Bucket.Generations.data()));
	const __m512i Generations = _mm512_cvtepu32_epi64(PackedGenerations);
	return (_mm512_cmpeq_epi64_mask(Ids, Id) & _mm512_cmpeq_epi64_mask(Generations, Generation)) != 0;
#else
	static_cast<void>(Bucket);
	static_cast<void>(Owner);
	return false;
#endif
}
}

#undef NEXUSRESERVATIONS_OWNER_AVX512
#undef NEXUSRESERVATIONS_OWNER_AVX2
#undef NEXUSRESERVATIONS_OWNER_X64
