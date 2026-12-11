#include "Geometry/FoliageFusedMath.h"
#include <cmath>

#if defined(_M_X64) && defined(_MSC_VER) && !defined(__clang__)
#include <immintrin.h>
#include <intrin.h>
#endif

namespace Nexus::Foliage
{
bool FFoliageFusedMath::HasNativeFma() noexcept
{
#if defined(_M_X64) && defined(_MSC_VER) && !defined(__clang__)
	static const bool bIsAvailable = DetectNativeFma();
	return bIsAvailable;
#else
	return false;
#endif
}

#if defined(_M_X64) && defined(_MSC_VER) && !defined(__clang__)
bool FFoliageFusedMath::DetectNativeFma() noexcept
{
	int Registers[4];
	__cpuid(Registers, 1);
	constexpr int FmaAndOsAvxMask = (1 << 12) | (1 << 27) | (1 << 28);
	constexpr unsigned long long XmmAndYmmMask = (1ULL << 1) | (1ULL << 2);
	return (Registers[2] & FmaAndOsAvxMask) == FmaAndOsAvxMask && (_xgetbv(0) & XmmAndYmmMask) == XmmAndYmmMask;
}
#endif
}
