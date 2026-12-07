#pragma once

#include "Scheduler/Data/Enums/ESchedulerDisposition.h"
#include "Scheduler/Data/SchedulerTypes.h"
#include "Scheduler/SchedulerLimits.h"
#include <optional>

namespace Nexus::Scheduler
{
struct FSchedulerDecision
{
	FSchedulerWorkId WorkId = 0;
	ESchedulerDisposition Disposition = ESchedulerDisposition::WaitingForCadence;
	// Present only for due work the caller may resubmit.
	std::optional<FSchedulerTick> FirstEligibleTick{};
	// Non-running decisions carry InvalidRunOrdinal.
	FSchedulerCount RunOrdinal = FSchedulerLimits::InvalidRunOrdinal;

	[[nodiscard]] bool operator==(const FSchedulerDecision&) const = default;
};
}
