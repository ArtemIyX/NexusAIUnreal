#include "Hearing/Hearing.h"

#include "HearingPrepared.h"
#include "HearingPropagation.h"
#include "Hearing/Data/Structs/HearingSound.h"
#include "Hearing/HearingCategoryRef.h"

#include <algorithm>
#include <functional>

#if (defined(_M_X64) || defined(__x86_64__)) && !defined(_M_ARM64EC) && !defined(__arm64ec__) \
	&& !defined(NEXUS_HEARING_FORCE_SCALAR_RANGE)
#include <emmintrin.h>
#define NEXUS_HEARING_NATIVE_RANGE 1
#endif

namespace Nexus::Hearing
{
bool FHearing::HasNativeRangeBatch() noexcept
{
#ifdef NEXUS_HEARING_NATIVE_RANGE
	return true;
#else
	return false;
#endif
}

EHearingStatus FHearing::CheckRangeBatch(const FHearingCategoryRef& Category, const FHearingSound& Sound,
	const std::span<const FHearingPosition> Listeners, const std::span<EHearingStatus> Output) const noexcept
{
	if (!Prepared)
	{
		return EHearingStatus::Uninitialized;
	}
	if (Listeners.size() > Prepared->GetConfig().MaxPairs)
	{
		return EHearingStatus::PairLimit;
	}
	if (Output.size() < Listeners.size())
	{
		return EHearingStatus::OutputTooSmall;
	}
	if (Listeners.empty())
	{
		return EHearingStatus::Ok;
	}
	const std::span<EHearingStatus> Written = Output.first(Listeners.size());
	const std::less<const void*> Before;
	if (Before(Listeners.data(), Written.data() + Written.size())
		&& Before(Written.data(), Listeners.data() + Listeners.size()))
	{
		return EHearingStatus::OverlappingOutput;
	}
	const EHearingStatus Status = ValidateReference(Category, Sound.Category);
	if (Status != EHearingStatus::Ok)
	{
		std::fill(Written.begin(), Written.end(), Status);
		return EHearingStatus::Ok;
	}
	FHearingPropagation::CheckRangeBatch(
		Prepared->GetConfig(), Prepared->GetCategories()[Category.Index], Sound, Listeners, Written);
	return EHearingStatus::Ok;
}

#ifdef NEXUS_HEARING_NATIVE_RANGE
class FHearingSseRange
{
public:
	static constexpr std::size_t LaneCount = 2;

	static void CheckTwo(const FHearingPosition& Source, const std::span<const FHearingPosition, LaneCount> Listeners,
		const std::span<EHearingStatus, LaneCount> Output, double CoordinateLimit, double MaxRangeSquared) noexcept;

private:
	[[nodiscard]] static __m128d GetSquaredDelta(__m128d Coordinates, __m128d Valid, double Origin) noexcept;
};

__m128d FHearingSseRange::GetSquaredDelta(const __m128d Coordinates, const __m128d Valid, const double Origin) noexcept
{
	// Invalid coordinates never participate in arithmetic.
	const __m128d Delta = _mm_sub_pd(_mm_set1_pd(Origin), _mm_and_pd(Coordinates, Valid));
	return _mm_mul_pd(Delta, Delta);
}

void FHearingSseRange::CheckTwo(const FHearingPosition& Source,
	const std::span<const FHearingPosition, LaneCount> Listeners, const std::span<EHearingStatus, LaneCount> Output,
	const double CoordinateLimit, const double MaxRangeSquared) noexcept
{
	const __m128d X = _mm_set_pd(Listeners[1].X, Listeners[0].X);
	const __m128d Y = _mm_set_pd(Listeners[1].Y, Listeners[0].Y);
	const __m128d Z = _mm_set_pd(Listeners[1].Z, Listeners[0].Z);
	const __m128d Sign = _mm_set1_pd(-0.0);
	const __m128d Limit = _mm_set1_pd(CoordinateLimit);
	const __m128d ValidXY =
		_mm_and_pd(_mm_cmple_pd(_mm_andnot_pd(Sign, X), Limit), _mm_cmple_pd(_mm_andnot_pd(Sign, Y), Limit));
	const __m128d Valid = _mm_and_pd(ValidXY, _mm_cmple_pd(_mm_andnot_pd(Sign, Z), Limit));
	const __m128d Dx = GetSquaredDelta(X, Valid, Source.X);
	const __m128d Dy = GetSquaredDelta(Y, Valid, Source.Y);
	const __m128d Dz = GetSquaredDelta(Z, Valid, Source.Z);
	// Match the scalar association for exact decisions at the range edge.
	const __m128d Squared = _mm_add_pd(_mm_add_pd(Dx, Dy), Dz);
	const unsigned ValidMask = static_cast<unsigned>(_mm_movemask_pd(Valid));
	const unsigned FarMask =
		static_cast<unsigned>(_mm_movemask_pd(_mm_cmpgt_pd(Squared, _mm_set1_pd(MaxRangeSquared))));
	for (std::size_t Lane = 0; Lane < LaneCount; ++Lane)
	{
		const unsigned Bit = 1U << Lane;
		Output[Lane] = (ValidMask & Bit) == 0 ? EHearingStatus::InvalidInput
					 : (FarMask & Bit) != 0   ? EHearingStatus::OutOfRange
											  : EHearingStatus::Ok;
	}
}
#endif

void FHearingPropagation::CheckRangeBatch(const FHearingConfig& Config, const FHearingCategory& Category,
	const FHearingSound& Sound, const std::span<const FHearingPosition> Listeners,
	const std::span<EHearingStatus> Output) noexcept
{
	if (!IsSourceValid(Config, Sound))
	{
		std::fill(Output.begin(), Output.end(), EHearingStatus::InvalidInput);
		return;
	}
	const double MaxRangeSquared = Category.MaxRangeM * Category.MaxRangeM;
	std::size_t Index = 0;
#ifdef NEXUS_HEARING_NATIVE_RANGE
	constexpr std::size_t Lanes = FHearingSseRange::LaneCount;
	for (; Listeners.size() - Index >= Lanes; Index += Lanes)
	{
		FHearingSseRange::CheckTwo(Sound.Source, Listeners.subspan(Index).first<Lanes>(),
			Output.subspan(Index).first<Lanes>(), Config.MaxAbsCoordinateM, MaxRangeSquared);
	}
#endif
	for (; Index < Listeners.size(); ++Index)
	{
		Output[Index] = CheckListenerRange(Config, Sound.Source, Listeners[Index], MaxRangeSquared);
	}
}
} // namespace Nexus::Hearing
