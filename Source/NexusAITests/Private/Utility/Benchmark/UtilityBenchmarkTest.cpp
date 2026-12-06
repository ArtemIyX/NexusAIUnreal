#include "UtilityBenchmarkCase.h"

#include "UtilityBenchmarkFixture.h"

#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include <algorithm>
#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityBenchmarkTest, "NexusAI.Performance.Utility.Baseline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

bool FUtilityBenchmarkTest::RunTest(const FString&)
{
	constexpr std::array<FUtilityBenchmarkCase, 8> Cases{{
		{1, false, false},
		{1, false, true},
		{1, true, false},
		{1, true, true},
		{100, false, false},
		{100, false, true},
		{100, true, false},
		{100, true, true},
	}};
	constexpr FUtilityIndex SampleCount = 41;
	constexpr FUtilityIndex P95Index = (SampleCount * 95 + 99) / 100 - 1;
	constexpr double MicrosecondsPerSecond = 1000000.0;

	FUtilityIndex ExpectedChecksum = 0;
	for (const FUtilityBenchmarkCase& Case : Cases)
	{
		const FUtilityBenchmarkFixture Fixture(Case.AgentCount, Case.bUsesSampledCurves, Case.bHasDiagnostics);
		const FString Label = FString::Printf(TEXT("NexusUtility.Bench.%s.Agents%llu.Diagnostics%s"),
			Case.bUsesSampledCurves ? TEXT("LUT64") : TEXT("Identity"),
			static_cast<unsigned long long>(Case.AgentCount), Case.bHasDiagnostics ? TEXT("On") : TEXT("Off"));

		// Warm the same input and output buffers before opening a timing scope.
		const FUtilityIndex WarmupChecksum = Fixture.EvaluateBatch();
		if (WarmupChecksum == 0)
		{
			for (FUtilityIndex Index = 0; Index < Case.AgentCount; ++Index)
			{
				const FUtilityResult Result = Fixture.EvaluateAgent(Index);
				if (Result.Selection)
				{
					continue;
				}
				constexpr FUtilityIndex MissingIndex = static_cast<FUtilityIndex>(-1);
				const FUtilityIndex SampleIndex =
					Result.Failure ? Result.Failure->CurveSampleIndex.value_or(MissingIndex) : MissingIndex;
				AddError(FString::Printf(TEXT("%s agent=%llu status=%d reason=%d curve_sample=%lld"), *Label,
					static_cast<unsigned long long>(Index), static_cast<int>(Result.Status),
					Result.Failure ? static_cast<int>(Result.Failure->Reason) : -1,
					SampleIndex == MissingIndex ? -1LL : static_cast<long long>(SampleIndex)));
				return false;
			}
			AddError(FString::Printf(TEXT("%s produced an empty checksum during warmup"), *Label));
			return false;
		}
		if (!Case.bHasDiagnostics)
		{
			ExpectedChecksum = WarmupChecksum;
		}

		std::array<double, SampleCount> Samples;
		for (double& Sample : Samples)
		{
			FUtilityIndex Checksum = 0;
			{
				TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(*Label);
				const double Start = FPlatformTime::Seconds();
				Checksum = Fixture.EvaluateBatch();
				Sample = (FPlatformTime::Seconds() - Start) * MicrosecondsPerSecond
					   / FUtilityBenchmarkFixture::EvaluationsPerBatch;
			}
			TestEqual(TEXT("Every batch returns the same selection checksum"), Checksum, ExpectedChecksum);
		}
		std::sort(Samples.begin(), Samples.end());
		AddInfo(FString::Printf(
			TEXT("NexusUtilityBench %s calls_per_batch=%llu samples=%llu median_us=%.3f p95_us=%.3f min_us=%.3f"),
			*Label, static_cast<unsigned long long>(FUtilityBenchmarkFixture::EvaluationsPerBatch),
			static_cast<unsigned long long>(SampleCount), Samples[SampleCount / 2], Samples[P95Index],
			Samples.front()));
	}
	return true;
}
}

#endif
