#pragma once

#include "Scheduler/Data/SchedulerTypes.h"
#include <optional>

namespace Nexus::Scheduler
{
struct FSchedulerState
{
	std::optional<FSchedulerTick> LastSuccessfulTick;
	FSchedulerLevel ActiveLevel = 0;
	FSchedulerCount HeadroomStreak = 0;

	[[nodiscard]] bool operator==(const FSchedulerState&) const = default;
};
}
