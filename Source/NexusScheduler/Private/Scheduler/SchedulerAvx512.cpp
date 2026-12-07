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
NEXUSSCHEDULER_AVX512 FSchedulerLaneMask FSchedulerSimd::ValidateAvx512(
	const FSchedulerValidationLanes& Lanes, const FSchedulerTick Tick) noexcept
{
	const __m512i Zero = _mm512_setzero_si512();
	const FSchedulerLaneMask NoId = _mm512_cmpeq_epi64_mask(_mm512_loadu_si512(Lanes.WorkIds.data()), Zero);
	const FSchedulerLaneMask NoGlobal = _mm512_cmpeq_epi64_mask(_mm512_loadu_si512(Lanes.GlobalCosts.data()), Zero);
	const FSchedulerLaneMask NoSlice = _mm512_cmpeq_epi64_mask(_mm512_loadu_si512(Lanes.SliceCosts.data()), Zero);
	const FSchedulerLaneMask Future = _mm512_cmp_epu64_mask(_mm512_loadu_si512(Lanes.BacklogTicks.data()),
		_mm512_set1_epi64(std::bit_cast<std::int64_t>(Tick)), _MM_CMPINT_NLE);
	const FSchedulerLaneMask BadClass = _mm512_cmp_epi64_mask(_mm512_loadu_si512(Lanes.WorkClasses.data()),
		_mm512_set1_epi64(static_cast<std::int64_t>(ESchedulerWorkClass::Background)), _MM_CMPINT_NLE);
	const FSchedulerLaneMask BadDispatch = _mm512_cmp_epi64_mask(_mm512_loadu_si512(Lanes.DispatchKinds.data()),
		_mm512_set1_epi64(static_cast<std::int64_t>(ESchedulerDispatchKind::ExplicitEvent)), _MM_CMPINT_NLE);
	return NoId | NoGlobal | NoSlice | Future | BadClass | BadDispatch;
}

NEXUSSCHEDULER_AVX512 FSchedulerEligibilityMasks FSchedulerSimd::EligibleAvx512(
	const FSchedulerEligibilityLanes& Lanes, const FSchedulerBudgetUnits GlobalCapacity) noexcept
{
	const __m512i Phase =
		_mm512_and_si512(_mm512_loadu_si512(Lanes.OwnerKeys.data()), _mm512_loadu_si512(Lanes.PeriodMasks.data()));
	const FSchedulerLaneMask PhaseMatch =
		_mm512_cmpeq_epi64_mask(Phase, _mm512_loadu_si512(Lanes.TickRemainders.data()));
	const FSchedulerLaneMask FitsGlobal = _mm512_cmp_epi64_mask(
		_mm512_loadu_si512(Lanes.GlobalCosts.data()), _mm512_set1_epi64(GlobalCapacity), _MM_CMPINT_LE);
	const FSchedulerLaneMask FitsSlice = _mm512_cmp_epi64_mask(
		_mm512_loadu_si512(Lanes.SliceCosts.data()), _mm512_loadu_si512(Lanes.SliceCapacities.data()), _MM_CMPINT_LE);
	return {(PhaseMatch & Lanes.HasFastCadence) | Lanes.ForceDue, FitsGlobal & FitsSlice};
}

NEXUSSCHEDULER_AVX512 FSchedulerLaneMask FSchedulerSimd::LessAvx512(
	const FSchedulerLaneValues& Keys, const std::uint64_t Pivot) noexcept
{
	return _mm512_cmp_epu64_mask(
		_mm512_loadu_si512(Keys.data()), _mm512_set1_epi64(std::bit_cast<std::int64_t>(Pivot)), _MM_CMPINT_LT);
}
}
#endif
