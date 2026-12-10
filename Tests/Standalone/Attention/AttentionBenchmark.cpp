#include "AttentionAllocationProbe.h"
#include "Bench/AttentionBenchRunner.h"

#include <array>
#include <cstdio>

int main()
{
	using namespace Nexus::Attention::Tests;
	constexpr std::size_t NearListeners = 100;
	constexpr std::size_t FarListeners = 500;
	constexpr std::array<FAttentionBenchCase, 4> Cases{{
		{"idle_diffuse", EAttentionBenchWorkload::IdleDiffuse, NearListeners, FarListeners, 1},
		{"focused_crowd", EAttentionBenchWorkload::FocusedCrowd, NearListeners, 0, 8},
		{"repetition", EAttentionBenchWorkload::Repetition, NearListeners, FarListeners, 4},
		{"saturation", EAttentionBenchWorkload::Saturation, NearListeners, FarListeners, 32},
	}};
	if (!FAttentionAllocationProbe::Calibrate())
	{
		std::fputs("allocation probe calibration failed\n", stderr);
		return 1;
	}

	std::puts("record,workload,stage,samples,p50_us,p95_us,p99_us,max_us");
	for (const FAttentionBenchCase& Case : Cases)
	{
		if (!FAttentionBenchRunner::Run(Case))
		{
			return 1;
		}
	}
	return 0;
}
