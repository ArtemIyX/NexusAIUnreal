#pragma once

#include "Scheduler/Data/Enums/ESchedulerStatus.h"
#include "Scheduler/Data/SchedulerTypes.h"

namespace Nexus::Scheduler
{
struct FSchedulerTickResult
{
	ESchedulerStatus Status = ESchedulerStatus::Uninitialized;
	FSchedulerCount DecisionCount = 0;
	FSchedulerCount SliceSummaryCount = 0;
	FSchedulerCount RunCount = 0;
	FSchedulerBudgetUnits AdmittedGlobalCost = 0;
	bool bHasProtectedShortfall = false;
	FSchedulerLevel AppliedLevel = 0;
	FSchedulerLevel NextLevel = 0;

	[[nodiscard]] bool operator==(const FSchedulerTickResult&) const = default;
};
}
