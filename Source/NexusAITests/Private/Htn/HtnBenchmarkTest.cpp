#include "HtnBenchmarkWorkload.h"
#include "Htn/HtnDomain.h"
#include "Htn/HtnPlanner.h"
#include "Htn/HtnWorkspace.h"
#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <chrono>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HTN::Tests
{
class FHtnBenchmarkCase
{
public:
	explicit FHtnBenchmarkCase(const FHtnBenchmarkWorkload& InWorkload)
		: Workload(InWorkload)
	{
	}
	void Measure(FAutomationTestBase& Test) const;

private:
	using FClock = std::chrono::steady_clock;
	static constexpr std::size_t SampleCount = 41;
	static constexpr std::size_t P95Index = (SampleCount * 95 + 99) / 100 - 1;
	static constexpr std::size_t PlansPerSample = 1024;
	using FSamples = std::array<double, SampleCount>;
	using FPrintedCount = unsigned long long;

	static double NanosecondsSince(FClock::time_point Start);
	bool MeasurePreparation(FAutomationTestBase& Test, FSamples& Samples) const;
	bool MeasurePlanning(FAutomationTestBase& Test, FSamples& Samples, FHtnResult& Result) const;
	void Report(FAutomationTestBase& Test, FSamples& Preparation, FSamples& Planning, const FHtnResult& Result) const;

	const FHtnBenchmarkWorkload& Workload;
};

double FHtnBenchmarkCase::NanosecondsSince(const FClock::time_point Start)
{
	return std::chrono::duration<double, std::nano>(FClock::now() - Start).count();
}

bool FHtnBenchmarkCase::MeasurePreparation(FAutomationTestBase& Test, FSamples& Samples) const
{
	const FHtnDomainDefinition Input = Workload.Definition();
	for (double& Sample : Samples)
	{
		FHtnDomain Domain;
		const FClock::time_point Start = FClock::now();
		const FHtnDiagnostic Diagnostic = Domain.Prepare(Input);
		Sample = NanosecondsSince(Start);
		if (!Test.TestTrue(TEXT("Benchmark preparation succeeded"), Diagnostic.Error == EHtnValidationError::None))
		{
			return false;
		}
	}
	return true;
}

bool FHtnBenchmarkCase::MeasurePlanning(FAutomationTestBase& Test, FSamples& Samples, FHtnResult& Result) const
{
	FHtnDomain Domain;
	if (!Test.TestTrue(TEXT("Prepare planning workload"),
			Domain.Prepare(Workload.Definition()).Error == EHtnValidationError::None))
	{
		return false;
	}

	FHtnWorkspace Workspace{{64, 32, 32, 32}};
	std::array<FHtnPlanStep, 32> Steps{};
	std::array<FHtnMethodTraceEntry, 32> Trace{};
	const FHtnPlanOutput Output{Steps, Trace};
	Result = FHtnPlanner::Plan(Domain, Workload.Request, Workspace, Output);
	if (!Test.TestTrue(TEXT("Planning warmup result"), Workload.ValidateResult(Result)))
	{
		return false;
	}
	for (double& Sample : Samples)
	{
		FHtnOperationCount Operations = 0;
		const FClock::time_point Start = FClock::now();
		for (std::size_t Iteration = 0; Iteration < PlansPerSample; ++Iteration)
		{
			const FHtnResult Current = FHtnPlanner::Plan(Domain, Workload.Request, Workspace, Output);
			Operations += Current.Stats.Operations;
		}
		Sample = NanosecondsSince(Start) / PlansPerSample;
		if (!Test.TestTrue(TEXT("Stable operation count"), Operations == Result.Stats.Operations * PlansPerSample))
		{
			return false;
		}
	}
	return true;
}

void FHtnBenchmarkCase::Report(
	FAutomationTestBase& Test, FSamples& Preparation, FSamples& Planning, const FHtnResult& Result) const
{
	std::sort(Preparation.begin(), Preparation.end());
	std::sort(Planning.begin(), Planning.end());
	const FHtnSearchStats& Stats = Result.Stats;
	Test.AddInfo(FString::Printf(
		TEXT("HTN %s P/C/M/S=%llu/%llu/%llu/%llu prepare ns median/P95=%.1f/%.1f "
			 "plan ns median/P95=%.1f/%.1f operations=%llu backtracks=%llu peaks A/C/S/T=%llu/%llu/%llu/%llu"),
		UTF8_TO_TCHAR(Workload.Label), static_cast<FPrintedCount>(Workload.Primitives.size()),
		static_cast<FPrintedCount>(Workload.Compounds.size()), static_cast<FPrintedCount>(Workload.Methods.size()),
		static_cast<FPrintedCount>(Workload.Subtasks.size()), Preparation[SampleCount / 2], Preparation[P95Index],
		Planning[SampleCount / 2], Planning[P95Index], static_cast<FPrintedCount>(Stats.Operations),
		static_cast<FPrintedCount>(Stats.Backtracks), static_cast<FPrintedCount>(Stats.PeakAgendaNodes),
		static_cast<FPrintedCount>(Stats.PeakChoices), static_cast<FPrintedCount>(Stats.PeakSteps),
		static_cast<FPrintedCount>(Stats.PeakTraceEntries)));
}

void FHtnBenchmarkCase::Measure(FAutomationTestBase& Test) const
{
	FSamples Preparation{};
	FSamples Planning{};
	FHtnResult Result{};
	if (MeasurePreparation(Test, Preparation) && MeasurePlanning(Test, Planning, Result))
	{
		Report(Test, Preparation, Planning, Result);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHtnBenchmarkTest, "NexusAI.Performance.HTN",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

bool FHtnBenchmarkTest::RunTest(const FString&)
{
	FHtnBenchmarkCase{FHtnBenchmarkWorkload::MakeImmediate()}.Measure(*this);
	FHtnBenchmarkCase{FHtnBenchmarkWorkload::MakeSearchArea()}.Measure(*this);
	FHtnBenchmarkCase{FHtnBenchmarkWorkload::MakeDeep()}.Measure(*this);
	FHtnBenchmarkCase{FHtnBenchmarkWorkload::MakeRejectedGuards()}.Measure(*this);
	FHtnBenchmarkCase{FHtnBenchmarkWorkload::MakeBacktracking()}.Measure(*this);
	FHtnBenchmarkCase{FHtnBenchmarkWorkload::MakeBudget()}.Measure(*this);
	return true;
}
}

#endif
