#pragma once

#include "Utility/NexusUtilityAgentComponent.h"
#include "Scheduler/Data/SchedulerTypes.h"

#include <optional>

namespace Nexus::Utility
{
struct FUtilityWorldAgent
{
	TWeakObjectPtr<UNexusUtilityAgentComponent> Component;
	Scheduler::FSchedulerWorkId Id = 0;
	std::optional<Scheduler::FSchedulerTick> FirstEligible;
};
}
