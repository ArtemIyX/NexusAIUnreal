#pragma once

#ifndef NEXUSCONDITIONVM_BATCH_MODE
#define NEXUSCONDITIONVM_BATCH_MODE 2
#endif

static_assert(NEXUSCONDITIONVM_BATCH_MODE >= 0 && NEXUSCONDITIONVM_BATCH_MODE <= 2);

#if (defined(_M_X64) || defined(__x86_64__)) && NEXUSCONDITIONVM_BATCH_MODE != 0
#define NEXUSCONDITIONVM_HAS_AVX2 1
#if defined(__clang__) || defined(__GNUC__)
#define NEXUSCONDITIONVM_AVX2_TARGET __attribute__((target("avx2")))
#define NEXUSCONDITIONVM_AVX2_INLINE inline __attribute__((target("avx2"), always_inline))
#define NEXUSCONDITIONVM_AVX2_ENTRY __attribute__((target("avx2"), noinline))
#else
#define NEXUSCONDITIONVM_AVX2_TARGET
#define NEXUSCONDITIONVM_AVX2_INLINE __forceinline
#define NEXUSCONDITIONVM_AVX2_ENTRY __declspec(noinline)
#endif
#else
#define NEXUSCONDITIONVM_HAS_AVX2 0
#endif

#if NEXUSCONDITIONVM_HAS_AVX2 && NEXUSCONDITIONVM_BATCH_MODE == 2
#define NEXUSCONDITIONVM_USE_BOUND_BYTES 1
#else
#define NEXUSCONDITIONVM_USE_BOUND_BYTES 0
#endif
