#include "SchedulerBenchmarkOptions.h"
#include "Scheduler/Scheduler.h"

namespace Nexus::Scheduler::Tests
{
bool FSchedulerBenchmarkOptions::Parse(const int ArgCount, char* const Arguments[]) noexcept
{
	if (ArgCount > 4)
	{
		return false;
	}
	if (ArgCount >= 2 && !SelectBackend(Arguments[1]))
	{
		return false;
	}
	if (ArgCount >= 3)
	{
		const std::string_view Order = Arguments[2];
		if (Order != "sorted" && Order != "shuffled")
		{
			return false;
		}
		bIsShuffled = Order == "shuffled";
	}
	if (ArgCount == 4)
	{
		const std::string_view Matrix = Arguments[3];
		if (Matrix != "standard" && Matrix != "gates")
		{
			return false;
		}
		bHasGateSweep = Matrix == "gates";
	}
	return true;
}

bool FSchedulerBenchmarkOptions::SelectBackend(std::string_view Mode) noexcept
{
#if defined(NEXUSSCHEDULER_BENCH_LEGACY)
	return Mode == "legacy";
#else
	if (Mode == "auto" || Mode == "scalar_fast")
	{
		Backend = Mode == "auto" ? ESchedulerBackend::Auto : ESchedulerBackend::ScalarFast;
		return true;
	}
	const std::size_t Split = Mode.find('_');
	const std::string_view Isa = Mode.substr(0, Split);
	if (Isa != "avx2" && Isa != "avx512")
	{
		return false;
	}
	Backend = Isa == "avx2" ? ESchedulerBackend::AVX2 : ESchedulerBackend::AVX512;
	const std::string_view Sort = Split == std::string_view::npos ? std::string_view{} : Mode.substr(Split + 1);
	if (!Sort.empty() && Sort != "id" && Sort != "rank" && Sort != "both" && Sort != "sort")
	{
		return false;
	}
	bUseSimdFilters = Sort != "sort";
	bUseSimdIdSort = Sort == "id" || Sort == "both" || !bUseSimdFilters;
	bUseSimdCandidateSort = Sort == "rank" || Sort == "both" || !bUseSimdFilters;
	return FScheduler::IsBackendAvailable(Backend);
#endif
}

void FSchedulerBenchmarkOptions::Configure(FSchedulerConfig& Config) const noexcept
{
#if defined(NEXUSSCHEDULER_BENCH_LEGACY)
	static_cast<void>(Config);
#else
	Config.Backend = Backend;
	Config.bUseSimdIdSort = bUseSimdIdSort;
	Config.bUseSimdCandidateSort = bUseSimdCandidateSort;
	Config.bUseSimdFilters = bUseSimdFilters;
#endif
}
}
