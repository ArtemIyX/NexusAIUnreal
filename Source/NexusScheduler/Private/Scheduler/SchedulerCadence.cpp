#include "Scheduler/Scheduler.h"
#include "SchedulerTickPlan.h"

#include <bit>

namespace Nexus::Scheduler
{
FSchedulerCadenceParams FScheduler::PrepareCadence(const FSchedulerTick Tick, const FSchedulerTick Period) noexcept
{
	const bool bIsPowerOfTwo = std::has_single_bit(Period);
	const FSchedulerTick Mask = Period - 1;
	return {Period, bIsPowerOfTwo ? Tick & Mask : Tick % Period, Mask, bIsPowerOfTwo};
}

void FScheduler::PrepareSliceFacts(FSchedulerTickPlan& Plan) const
{
	// Mix the slice into the owner key with unsigned 64-bit wrap, then reduce modulo the period.
	// Reducing the tick separately preserves cadence near the maximum logical tick.
	constexpr FSchedulerOwnerId SliceMultiplier = 0x9E3779B97F4A7C15ULL;
	Plan.SliceFacts.reserve(Slices.size());
	for (const FSchedulerSliceDefinition& Slice : Slices)
	{
		const FSchedulerOptionalPolicy& Policy = Slice.OptionalPolicies[Plan.Result.AppliedLevel];
		const FSchedulerCadenceParams Base = FScheduler::PrepareCadence(Plan.Tick, Slice.BasePeriodTicks);
		const FSchedulerCadenceParams Optional =
			Policy.PeriodTicks == Base.Period ? Base : FScheduler::PrepareCadence(Plan.Tick, Policy.PeriodTicks);
		const FSchedulerOwnerId Salt = static_cast<FSchedulerOwnerId>(Slice.SliceId) * SliceMultiplier;
		Plan.SliceFacts.push_back({Base, Optional, Salt, Slice.bIsProtected, Policy.bIsEnabled});
	}
}
}
