#pragma once

#include "SchedulerSimdTypes.h"

namespace Nexus::Scheduler
{
struct FSchedulerValidationLanes
{
	FSchedulerLaneValues WorkIds;
	FSchedulerLaneValues GlobalCosts;
	FSchedulerLaneValues SliceCosts;
	FSchedulerLaneValues WorkClasses;
	FSchedulerLaneValues DispatchKinds;
	FSchedulerLaneValues BacklogTicks;
};
}
