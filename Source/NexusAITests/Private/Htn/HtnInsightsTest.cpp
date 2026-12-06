#include "HtnBenchmarkWorkload.h"
#include "Htn/HtnDomain.h"
#include "Htn/HtnPlanner.h"
#include "Htn/HtnWorkspace.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"

namespace Nexus::HTN::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHtnInsightsTest, "NexusAI.Insights.HTN", EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

class FHtnInsightsCapture
{
public:
	static bool Run(
		FAutomationTestBase& Test, const TCHAR* Region, const FHtnBenchmarkWorkload& Case, std::size_t Iterations);
};

bool FHtnInsightsCapture::Run(
	FAutomationTestBase& Test, const TCHAR* Region, const FHtnBenchmarkWorkload& Case, const std::size_t Iterations)
{
	FHtnDomain Domain;
	FHtnWorkspace Workspace{{64, 32, 32, 32}};
	std::array<FHtnPlanStep, 32> Steps{};
	std::array<FHtnMethodTraceEntry, 32> Trace{};
	const FHtnPlanOutput Output{Steps, Trace};
	if (!Test.TestTrue(
			TEXT("Prepare profile domain"), Domain.Prepare(Case.Definition()).Error == EHtnValidationError::None))
	{
		return false;
	}
	const FHtnResult Expected = FHtnPlanner::Plan(Domain, Case.Request, Workspace, Output);
	if (!Test.TestTrue(TEXT("Warmup produces expected profile result"), Case.ValidateResult(Expected)))
	{
		return false;
	}

	std::size_t Operations = 0;
	std::size_t Backtracks = 0;
	bool bAreResultsValid = true;
	TRACE_BEGIN_REGION(Region)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(Region);
		for (std::size_t Iteration = 0; Iteration < Iterations; ++Iteration)
		{
			const FHtnResult Result = FHtnPlanner::Plan(Domain, Case.Request, Workspace, Output);
			Operations += Result.Stats.Operations;
			Backtracks += Result.Stats.Backtracks;
			bAreResultsValid &= Case.ValidateResult(Result);
		}
	}
	TRACE_END_REGION(Region)
	Test.AddInfo(FString::Printf(TEXT("%s plans=%llu operations=%u backtracks=%u peaks=%llu/%llu/%llu/%llu"), Region,
		static_cast<unsigned long long>(Iterations), Expected.Stats.Operations, Expected.Stats.Backtracks,
		static_cast<unsigned long long>(Expected.Stats.PeakAgendaNodes),
		static_cast<unsigned long long>(Expected.Stats.PeakChoices),
		static_cast<unsigned long long>(Expected.Stats.PeakSteps),
		static_cast<unsigned long long>(Expected.Stats.PeakTraceEntries)));
	return Test.TestTrue(TEXT("Capture preserves search results and counts"),
		bAreResultsValid && Operations == Expected.Stats.Operations * Iterations
			&& Backtracks == Expected.Stats.Backtracks * Iterations);
}

bool FHtnInsightsTest::RunTest(const FString&)
{
	using FCase = FHtnBenchmarkWorkload;
	constexpr FHtnIndex WideMethods = 128;
	constexpr FHtnIndex RollbackMethods = 64;
	constexpr std::size_t ShortIterations = 4096;
	constexpr std::size_t HeavyIterations = 128;
	bool bPassed =
		FHtnInsightsCapture::Run(*this, TEXT("NexusHTN_SearchArea"), FCase::MakeSearchArea(), ShortIterations);
	bPassed &= FHtnInsightsCapture::Run(*this, TEXT("NexusHTN_WideLate"),
		FCase::MakeWide("WideLate", WideMethods, WideMethods - 1, false), ShortIterations);
	bPassed &= FHtnInsightsCapture::Run(
		*this, TEXT("NexusHTN_WideEarly"), FCase::MakeWide("WideEarly", WideMethods, 0, false), ShortIterations);
	bPassed &= FHtnInsightsCapture::Run(*this, TEXT("NexusHTN_WideRollback"),
		FCase::MakeWide("WideRollback", RollbackMethods, RollbackMethods - 1, true), ShortIterations);
	bPassed &=
		FHtnInsightsCapture::Run(*this, TEXT("NexusHTN_HeavyBacktracking"), FCase::MakeBacktracking(), HeavyIterations);
	return bPassed;
}
}

#endif
