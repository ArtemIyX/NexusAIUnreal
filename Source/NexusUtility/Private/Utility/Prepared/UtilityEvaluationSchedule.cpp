#include "Utility/Prepared/UtilityEvaluationSchedule.h"

#include <limits>

namespace Nexus::Utility
{
FUtilityEvaluationSchedule::FUtilityEvaluationSchedule(
	FUtilityTick StartTick, FUtilityTick StableInterval, FUtilityTick AgentOrdinal)
	: StableInterval(StableInterval)
	  , LastTick(StartTick)
	  , NextTick(StartTick)
{
	if (StableInterval != 0)
	{
		const FUtilityTick Offset = AgentOrdinal % StableInterval;
		const FUtilityTick LatestTick = std::numeric_limits<FUtilityTick>::max();
		NextTick += Offset <= LatestTick - NextTick ? Offset : LatestTick - NextTick;
	}
}

bool FUtilityEvaluationSchedule::IsDue(const FUtilityEvaluationTiming& Timing) const
{
	if (Timing.bHasWakeEvent || !Timing.bIsStable || StableInterval == 0 || Timing.Now < LastTick)
	{
		return true;
	}

	return Timing.Now >= NextTick && (!bHasEvaluated || Timing.Now != LastTick);
}

void FUtilityEvaluationSchedule::RecordEvaluation(FUtilityTick Now)
{
	bHasEvaluated = true;
	LastTick = Now;
	const FUtilityTick LatestTick = std::numeric_limits<FUtilityTick>::max();
	NextTick = StableInterval <= LatestTick - Now ? Now + StableInterval : LatestTick;
}
}