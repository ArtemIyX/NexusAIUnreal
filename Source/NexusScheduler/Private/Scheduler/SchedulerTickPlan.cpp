#include "SchedulerTickPlan.h"

namespace Nexus::Scheduler
{
void FSchedulerTickPlan::Reset() noexcept
{
	Candidates.clear();
	WorkOrder.clear();
	DenseWorkOrder.clear();
	RequestSlices.clear();
	SliceFacts.clear();
	Decisions.clear();
	Result = {};
	Tick = 0;
	GlobalCapacity = 0;
	bAreDecisionsCanonical = false;
}
}
