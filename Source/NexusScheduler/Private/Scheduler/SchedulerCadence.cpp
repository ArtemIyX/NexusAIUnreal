#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerRequest.h"

namespace Nexus::Scheduler
{
bool FScheduler::IsDue(
	const FSchedulerRequest& Request, const FSchedulerTick Tick, const FSchedulerTick Period) noexcept
{
	if (Request.DispatchKind == ESchedulerDispatchKind::ExplicitEvent || Request.FirstEligibleTick)
	{
		return true;
	}
	// Mix the slice into the owner key with unsigned 64-bit wrap, then reduce modulo the period.
	// Reducing the tick separately preserves cadence near the maximum logical tick.
	constexpr FSchedulerOwnerId SliceMultiplier = 0x9E3779B97F4A7C15ULL;
	const FSchedulerOwnerId Key = Request.OwnerId ^ (static_cast<FSchedulerOwnerId>(Request.SliceId) * SliceMultiplier);
	return Tick % Period == Key % Period;
}
}
