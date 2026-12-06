#include "UtilityBenchmarkCase.h"
#include "UtilityComparisonFixture.h"

#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include <algorithm>
#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityComparisonBenchmarkTest, "NexusAI.Performance.Utility.Compare",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

bool FUtilityComparisonBenchmarkTest::RunTest(const FString&)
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
	constexpr std::array<const TCHAR*, 3> Paths{TEXT("Original"), TEXT("PreparedScalar"), TEXT("PreparedSimd")};
	constexpr FUtilityIndex SampleCount = 41;
	constexpr FUtilityIndex MedianIndex = SampleCount / 2;
	constexpr FUtilityIndex P95Index = (SampleCount * 95 + 99) / 100 - 1;
	constexpr double MicrosecondsPerSecond = 1000000.0;

	for (const FUtilityBenchmarkCase& Case : Cases)
	{
		const FUtilityBenchmarkFixture Reference(Case.AgentCount, Case.bUsesSampledCurves, Case.bHasDiagnostics);
		FUtilityComparisonFixture Prepared(Reference);
		if (!Prepared.CheckParity(*this))
		{
			return false;
		}

		const FUtilityIndex ExpectedChecksum = Reference.EvaluateBatch();
		if (!TestTrue(TEXT("Original and prepared paths all warm up successfully"),
				ExpectedChecksum > 0 && Prepared.MeasureScalarBatch() == ExpectedChecksum
					&& Prepared.MeasureSimdBatch() == ExpectedChecksum))
		{
			return false;
		}

		std::array<FString, Paths.size()> Labels;
		std::array<std::array<double, SampleCount>, Paths.size()> Samples;
		const FUtilityIndex PathCount = Case.AgentCount == 1 ? Paths.size() - 1 : Paths.size();
		for (FUtilityIndex Path = 0; Path < PathCount; ++Path)
		{
			Labels[Path] = FString::Printf(TEXT("NexusUtility.Compare.%s.%s.Agents%llu.Diagnostics%s"), Paths[Path],
				Case.bUsesSampledCurves ? TEXT("LUT64") : TEXT("Identity"),
				static_cast<unsigned long long>(Case.AgentCount), Case.bHasDiagnostics ? TEXT("On") : TEXT("Off"));
		}

		// Rotate the measurement order each round so one path does not always run first.
		for (FUtilityIndex Sample = 0; Sample < SampleCount; ++Sample)
		{
			for (FUtilityIndex Slot = 0; Slot < PathCount; ++Slot)
			{
				const FUtilityIndex Path = (Sample + Slot) % PathCount;
				FUtilityIndex Checksum = 0;
				{
					TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(*Labels[Path]);
					const double Start = FPlatformTime::Seconds();
					switch (Path)
					{
						case 0:
							Checksum = Reference.EvaluateBatch();
							break;
						case 1:
							Checksum = Prepared.MeasureScalarBatch();
							break;
						default:
							Checksum = Prepared.MeasureSimdBatch();
							break;
					}
					Samples[Path][Sample] = (FPlatformTime::Seconds() - Start) * MicrosecondsPerSecond
										  / FUtilityBenchmarkFixture::EvaluationsPerBatch;
				}
				TestEqual(TEXT("Timed batch produces matching selection checksum"), Checksum, ExpectedChecksum);
			}
		}

		for (FUtilityIndex Path = 0; Path < PathCount; ++Path)
		{
			std::sort(Samples[Path].begin(), Samples[Path].end());
			AddInfo(FString::Printf(
				TEXT("NexusUtilityCompare %s calls_per_batch=%llu samples=%llu median_us=%.4f p95_us=%.4f"),
				*Labels[Path], static_cast<unsigned long long>(FUtilityBenchmarkFixture::EvaluationsPerBatch),
				static_cast<unsigned long long>(SampleCount), Samples[Path][MedianIndex], Samples[Path][P95Index]));
		}
	}

	return true;
}
}
#endif
