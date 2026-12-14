#pragma once

#include <cstdint>

namespace Nexus::Scheduler::Tests
{
enum class ESchedulerBenchmarkWorkload : std::uint8_t
{
	SparsePeriodic,
	MixedSaturation,
	InterruptBursts,
	BacklogAging,
	DegradationRecovery,
};
}
