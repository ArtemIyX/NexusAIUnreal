#pragma once

#include "Scheduler/Data/Enums/ESchedulerDispatchKind.h"
#include "Scheduler/Data/Enums/ESchedulerWorkClass.h"
#include "Scheduler/Data/SchedulerTypes.h"
#include <optional>

namespace Nexus::Scheduler
{
struct FSchedulerRequest
{
	FSchedulerWorkId WorkId = 0;
	FSchedulerOwnerId OwnerId = 0;
	FSchedulerSliceId SliceId = 0;
	ESchedulerWorkClass WorkClass = ESchedulerWorkClass::Normal;
	FSchedulerPriority BasePriority = 0;
	FSchedulerBudgetUnits GlobalCost = 0;
	FSchedulerBudgetUnits SliceCost = 0;
	ESchedulerDispatchKind DispatchKind = ESchedulerDispatchKind::Periodic;
	std::optional<FSchedulerTick> FirstEligibleTick{};
};
}
