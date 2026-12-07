#pragma once

#if (defined(_M_X64) || defined(__x86_64__)) && (defined(_MSC_VER) || defined(__clang__) || defined(__GNUC__))
#define NEXUSSCHEDULER_X64_SIMD 1
#if defined(__clang__) || defined(__GNUC__)
#define NEXUSSCHEDULER_AVX2 __attribute__((target("avx2"), noinline))
#define NEXUSSCHEDULER_AVX512 __attribute__((target("avx512f"), noinline))
#define NEXUSSCHEDULER_AVX2_INLINE inline __attribute__((target("avx2"), always_inline))
#else
#define NEXUSSCHEDULER_AVX2 __declspec(noinline)
#define NEXUSSCHEDULER_AVX512 __declspec(noinline)
#define NEXUSSCHEDULER_AVX2_INLINE __forceinline
#endif
#else
#define NEXUSSCHEDULER_X64_SIMD 0
#endif
