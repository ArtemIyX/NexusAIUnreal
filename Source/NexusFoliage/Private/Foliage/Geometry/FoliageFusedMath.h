#pragma once

#include "Foliage/Data/Structs/FoliageVector.h"
#include <cmath>

#if defined(_M_X64) && defined(_MSC_VER) && !defined(__clang__)
#include <immintrin.h>
#endif

namespace Nexus::Foliage
{
class FFoliageFusedMath
{
public:
	[[nodiscard]] static bool HasNativeFma() noexcept;
	[[nodiscard]] static double SqrtPositive(const double Value) noexcept
	{
#if defined(_M_X64) && defined(_MSC_VER) && !defined(__clang__)
		return _mm_cvtsd_f64(_mm_sqrt_sd(_mm_setzero_pd(), _mm_set_sd(Value)));
#else
		return std::sqrt(Value);
#endif
	}
	[[nodiscard]] static FFoliageVector Project(const FFoliageVector& From, const FFoliageVector& Direction,
		const double Length, const bool bHasNativeFma) noexcept
	{
#if defined(_M_X64) && defined(_MSC_VER) && !defined(__clang__)
		if (bHasNativeFma)
		{
			const __m128d L = _mm_set1_pd(Length);
			const __m128d XY = _mm_fmadd_pd(L, _mm_set_pd(Direction.Y, Direction.X), _mm_set_pd(From.Y, From.X));
			const __m128d Z = _mm_fmadd_sd(L, _mm_set_sd(Direction.Z), _mm_set_sd(From.Z));
			return {_mm_cvtsd_f64(XY), _mm_cvtsd_f64(_mm_unpackhi_pd(XY, XY)), _mm_cvtsd_f64(Z)};
		}
#else
		(void)bHasNativeFma;
#endif
		return {std::fma(Length, Direction.X, From.X), std::fma(Length, Direction.Y, From.Y),
			std::fma(Length, Direction.Z, From.Z)};
	}

private:
	[[nodiscard]] static bool DetectNativeFma() noexcept;
};
}
