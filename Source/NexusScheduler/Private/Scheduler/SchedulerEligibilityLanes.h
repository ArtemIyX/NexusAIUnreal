#pragma once

#include "SchedulerSimdTypes.h"

namespace Nexus::Scheduler
{
struct FSchedulerEligibilityLanes
{
	FSchedulerLaneValues OwnerKeys;
	FSchedulerLaneValues PeriodMasks;
	FSchedulerLaneValues TickRemainders;
	FSchedulerLaneValues GlobalCosts;
	FSchedulerLaneValues SliceCosts;
	FSchedulerLaneValues SliceCapacities;
	FSchedulerLaneMask HasFastCadence = 0;
	FSchedulerLaneMask ForceDue = 0;
	FSchedulerLaneMask Protected = 0;
	FSchedulerLaneMask Enabled = 0;
};
}
