#pragma once

#include "Scheduler/Data/SchedulerTypes.h"

namespace Nexus::Scheduler
{
struct FSchedulerDegradationConfig
{
	static constexpr std::uint32_t PermilleScale = 1'000;
	static constexpr std::uint32_t DefaultEnterPermille = 950;
	static constexpr std::uint32_t DefaultExitPermille = 850;
	static constexpr FSchedulerCount DefaultRecoveryTicks = 30;

	FSchedulerLevel LevelCount = 1;
	std::uint32_t EnterPermille = DefaultEnterPermille;
	std::uint32_t ExitPermille = DefaultExitPermille;
	FSchedulerCount RecoveryTicks = DefaultRecoveryTicks;
};
}
