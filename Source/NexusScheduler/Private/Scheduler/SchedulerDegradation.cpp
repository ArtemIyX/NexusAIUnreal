#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"

#include <cstdint>

namespace Nexus::Scheduler
{
FSchedulerState FScheduler::EvaluateNextState(const FSchedulerTickInput& Input) const noexcept
{
	FSchedulerState Next{Input.Tick, State.ActiveLevel, 0};
	if (!Input.Pressure)
	{
		return Next;
	}

	const FSchedulerPressure& Sample = *Input.Pressure;
	const std::uint64_t Demand =
		static_cast<std::uint64_t>(Sample.ProjectedDemand) * FSchedulerDegradationConfig::PermilleScale;
	const std::uint64_t Capacity = Sample.Capacity;
	if (Demand >= Capacity * Degradation.EnterPermille)
	{
		if (Next.ActiveLevel + 1 < Degradation.LevelCount)
		{
			++Next.ActiveLevel;
		}
		return Next;
	}
	if (Demand > Capacity * Degradation.ExitPermille)
	{
		return Next;
	}

	const bool bIsConsecutive = State.LastSuccessfulTick && Input.Tick - *State.LastSuccessfulTick == 1;
	// A committed streak is always below RecoveryTicks, so this increment fits the streak counter.
	Next.HeadroomStreak = bIsConsecutive ? State.HeadroomStreak + 1 : 1;
	if (Next.HeadroomStreak == Degradation.RecoveryTicks)
	{
		if (Next.ActiveLevel > 0)
		{
			--Next.ActiveLevel;
		}
		Next.HeadroomStreak = 0;
	}
	return Next;
}
}
