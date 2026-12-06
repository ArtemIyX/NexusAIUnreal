#include "GoapBenchmarkFixture.h"

#include "../GoapTestAssertions.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FGoapInsightsTest, "NexusAI.Performance.GOAP.Insights",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

void FGoapInsightsTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	const FGoapBenchmarkFixture Fixture;
	for (const FGoapBenchmarkCase& Case : Fixture.MakeCases())
	{
		OutBeautifiedNames.Emplace(Case.Name);
		OutTestCommands.Emplace(Case.Name);
	}
}

bool FGoapInsightsTest::RunTest(const FString& Parameters)
{
	const FGoapBenchmarkFixture Fixture;
	for (const FGoapBenchmarkCase& Case : Fixture.MakeCases())
	{
		if (Parameters != Case.Name)
		{
			continue;
		}

		FGoapWorkspace Workspace{Case.Request.Limits.NodeBudget};
		std::array<FGoapActionId, FGoapLimits::MaxSupportedDepth> Output{};
		const FGoapResult Warmup = FGoapPlanner::Plan(Case.Request, Workspace, Output);
		FGoapTestAssertions::ExpectStatus(*this, Warmup, Case.ExpectedStatus);
		TestEqual(TEXT("Expected admissions"), Warmup.Counters.AdmittedNodes, Case.ExpectedAdmissions);
		{
			TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(Case.Name);
			constexpr std::size_t Repetitions = 16;
			for (std::size_t Repeat = 0; Repeat < Repetitions; ++Repeat)
			{
				const FGoapResult Result = FGoapPlanner::Plan(Case.Request, Workspace, Output);
				FGoapTestAssertions::ExpectSameResult(*this, Result, Warmup);
			}
		}
		return true;
	}
	AddError(FString::Printf(TEXT("Unknown GOAP capture scenario '%s'"), *Parameters));
	return false;
}
}

#endif
