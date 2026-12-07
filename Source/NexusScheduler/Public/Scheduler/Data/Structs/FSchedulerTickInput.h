#pragma once

#include "Scheduler/Data/Structs/FSchedulerBudget.h"
#include "Scheduler/Data/Structs/FSchedulerPressure.h"
#include "Scheduler/Data/Structs/FSchedulerRequest.h"
#include "Scheduler/Data/SchedulerTypes.h"
#include <optional>
#include <span>

namespace Nexus::Scheduler
{
struct FSchedulerTickInput
{
	FSchedulerTick Tick = 0;
	std::span<const FSchedulerRequest> Requests;
	FSchedulerBudget Budget{};
	std::optional<FSchedulerPressure> Pressure{};
};
}
