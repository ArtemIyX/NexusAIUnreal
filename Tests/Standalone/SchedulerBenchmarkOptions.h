#pragma once

#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include <string_view>

namespace Nexus::Scheduler::Tests
{
struct FSchedulerBenchmarkOptions
{
	[[nodiscard]] bool Parse(int ArgCount, char* const Arguments[]) noexcept;
	void Configure(FSchedulerConfig& Config) const noexcept;

	bool bIsShuffled = false;
	bool bHasGateSweep = false;
#if !defined(NEXUSSCHEDULER_BENCH_LEGACY)
	ESchedulerBackend Backend = ESchedulerBackend::Auto;
	bool bUseSimdIdSort = false;
	bool bUseSimdCandidateSort = false;
	bool bUseSimdFilters = true;
#endif

private:
	[[nodiscard]] bool SelectBackend(std::string_view Mode) noexcept;
};
}
