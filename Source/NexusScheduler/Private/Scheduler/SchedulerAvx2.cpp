#include "SchedulerSimd.h"
#include "SchedulerEligibilityLanes.h"
#include "SchedulerValidationLanes.h"
#include "Scheduler/Data/Enums/ESchedulerDispatchKind.h"
#include "Scheduler/Data/Enums/ESchedulerWorkClass.h"

#if NEXUSSCHEDULER_X64_SIMD
#include <bit>
#include <immintrin.h>

namespace Nexus::Scheduler
{
class FSchedulerAvx2Vectors final
{
public:
	[[nodiscard]] static NEXUSSCHEDULER_AVX2_INLINE __m256i Load(const FSchedulerLaneValues& Values) noexcept
	{
		return _mm256_loadu_si256(reinterpret_cast<const __m256i*>(Values.data()));
	}

	[[nodiscard]] static NEXUSSCHEDULER_AVX2_INLINE __m256i UGreater(const __m256i Left, const __m256i Right) noexcept
	{
		constexpr std::int64_t SignBit = -0x7FFF'FFFF'FFFF'FFFFLL - 1;
		const __m256i Sign = _mm256_set1_epi64x(SignBit);
		return _mm256_cmpgt_epi64(_mm256_xor_si256(Left, Sign), _mm256_xor_si256(Right, Sign));
	}

	[[nodiscard]] static NEXUSSCHEDULER_AVX2_INLINE FSchedulerLaneMask Mask(const __m256i Bits) noexcept
	{
		return static_cast<FSchedulerLaneMask>(_mm256_movemask_pd(_mm256_castsi256_pd(Bits)));
	}
};

NEXUSSCHEDULER_AVX2 FSchedulerLaneMask FSchedulerSimd::ValidateAvx2(
	const FSchedulerValidationLanes& Lanes, const FSchedulerTick Tick) noexcept
{
	using V = FSchedulerAvx2Vectors;
	const __m256i Zero = _mm256_setzero_si256();
	const __m256i NoId = _mm256_cmpeq_epi64(V::Load(Lanes.WorkIds), Zero);
	const __m256i NoGlobal = _mm256_cmpeq_epi64(V::Load(Lanes.GlobalCosts), Zero);
	const __m256i NoSlice = _mm256_cmpeq_epi64(V::Load(Lanes.SliceCosts), Zero);
	const __m256i Future =
		V::UGreater(V::Load(Lanes.BacklogTicks), _mm256_set1_epi64x(std::bit_cast<std::int64_t>(Tick)));
	const __m256i BadClass = _mm256_cmpgt_epi64(
		V::Load(Lanes.WorkClasses), _mm256_set1_epi64x(static_cast<std::int64_t>(ESchedulerWorkClass::Background)));
	const __m256i BadDispatch = _mm256_cmpgt_epi64(V::Load(Lanes.DispatchKinds),
		_mm256_set1_epi64x(static_cast<std::int64_t>(ESchedulerDispatchKind::ExplicitEvent)));
	return V::Mask(_mm256_or_si256(_mm256_or_si256(NoId, NoGlobal),
		_mm256_or_si256(_mm256_or_si256(NoSlice, Future), _mm256_or_si256(BadClass, BadDispatch))));
}

NEXUSSCHEDULER_AVX2 FSchedulerEligibilityMasks FSchedulerSimd::EligibleAvx2(
	const FSchedulerEligibilityLanes& Lanes, const FSchedulerBudgetUnits GlobalCapacity) noexcept
{
	using V = FSchedulerAvx2Vectors;
	constexpr FSchedulerLaneMask LaneBits = 0xFU;
	const __m256i Phase = _mm256_and_si256(V::Load(Lanes.OwnerKeys), V::Load(Lanes.PeriodMasks));
	const FSchedulerLaneMask PhaseMatch = V::Mask(_mm256_cmpeq_epi64(Phase, V::Load(Lanes.TickRemainders)));
	const __m256i OverGlobal = _mm256_cmpgt_epi64(V::Load(Lanes.GlobalCosts), _mm256_set1_epi64x(GlobalCapacity));
	const __m256i OverSlice = _mm256_cmpgt_epi64(V::Load(Lanes.SliceCosts), V::Load(Lanes.SliceCapacities));
	return {(PhaseMatch & Lanes.HasFastCadence) | Lanes.ForceDue,
		LaneBits & ~V::Mask(_mm256_or_si256(OverGlobal, OverSlice))};
}

NEXUSSCHEDULER_AVX2 FSchedulerLaneMask FSchedulerSimd::LessAvx2(
	const FSchedulerLaneValues& Keys, const std::uint64_t Pivot) noexcept
{
	using V = FSchedulerAvx2Vectors;
	return V::Mask(V::UGreater(_mm256_set1_epi64x(std::bit_cast<std::int64_t>(Pivot)), V::Load(Keys)));
}
}
#endif
