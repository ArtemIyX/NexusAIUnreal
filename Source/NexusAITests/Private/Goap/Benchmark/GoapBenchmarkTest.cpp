#include "GoapBenchmarkFixture.h"

#include "../GoapTestAssertions.h"

#include "HAL/PlatformTime.h"

#include <algorithm>
#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
class FGoapBenchmarkRunner
{
public:
	static void RunCase(FAutomationTestBase& Test, const FGoapBenchmarkCase& Case);

private:
	static constexpr std::size_t CallsPerBatch = 256;
	static constexpr std::size_t SampleCount = 41;
	static constexpr std::size_t P95Index = (SampleCount * 95 + 99) / 100 - 1;
	static constexpr double MicrosecondsPerSecond = 1000000.0;
	using FOutput = std::array<FGoapActionId, FGoapLimits::MaxSupportedDepth>;
	using FSamples = std::array<double, SampleCount>;

	[[nodiscard]] static FGoapResult RunBatch(const FGoapRequest& Request, FGoapWorkspace& Workspace, FOutput& Output);
	[[nodiscard]] static const TCHAR* GetStatusLabel(EGoapStatus Status);
	static void Report(FAutomationTestBase& Test, const FGoapBenchmarkCase& Case, const FGoapResult& Baseline,
		const FSamples& Samples);
};

FGoapResult FGoapBenchmarkRunner::RunBatch(const FGoapRequest& Request, FGoapWorkspace& Workspace, FOutput& Output)
{
	FGoapResult Last;
	for (std::size_t Call = 0; Call < CallsPerBatch; ++Call)
	{
		Last = FGoapPlanner::Plan(Request, Workspace, Output);
	}
	return Last;
}

const TCHAR* FGoapBenchmarkRunner::GetStatusLabel(const EGoapStatus Status)
{
	switch (Status)
	{
		case EGoapStatus::Found:
			return TEXT("Found");
		case EGoapStatus::AlreadySatisfied:
			return TEXT("AlreadySatisfied");
		case EGoapStatus::NoPlanWithinLimits:
			return TEXT("NoPlanWithinLimits");
		case EGoapStatus::NodeBudgetExceeded:
			return TEXT("NodeBudgetExceeded");
		default:
			return TEXT("Unexpected");
	}
}

void FGoapBenchmarkRunner::RunCase(FAutomationTestBase& Test, const FGoapBenchmarkCase& Case)
{
	FGoapWorkspace Workspace{Case.Request.Limits.NodeBudget};
	FOutput Output{};
	const FGoapResult Baseline = RunBatch(Case.Request, Workspace, Output);
	FGoapTestAssertions::ExpectStatus(Test, Baseline, Case.ExpectedStatus);
	Test.TestEqual(TEXT("Expected plan steps"), Baseline.StepCount, Case.ExpectedSteps);
	Test.TestEqual(TEXT("Expected plan cost"), Baseline.TotalCost, Case.ExpectedCost);
	Test.TestEqual(TEXT("Expected admissions"), Baseline.Counters.AdmittedNodes, Case.ExpectedAdmissions);
	if (Baseline.Status == EGoapStatus::Found)
	{
		FGoapTestAssertions::ExpectReplay(Test, Case.Request, Baseline, Output);
	}
	const FOutput BaselineOutput = Output;

	FSamples Samples{};
	for (double& Sample : Samples)
	{
		const double Start = FPlatformTime::Seconds();
		const FGoapResult Result = RunBatch(Case.Request, Workspace, Output);
		Sample = (FPlatformTime::Seconds() - Start) * MicrosecondsPerSecond / CallsPerBatch;
		FGoapTestAssertions::ExpectSameResult(Test, Baseline, Result);
		Test.TestTrue(TEXT("Repeatable action output"), Output == BaselineOutput);
	}
	std::sort(Samples.begin(), Samples.end());
	Report(Test, Case, Baseline, Samples);
}

void FGoapBenchmarkRunner::Report(
	FAutomationTestBase& Test, const FGoapBenchmarkCase& Case, const FGoapResult& Baseline, const FSamples& Samples)
{
	Test.AddInfo(FString::Printf(
		TEXT(
			"NexusGoapBench %s actions=%llu status=%s steps=%llu cost=%llu admitted=%llu expanded=%llu cost_pruned=%llu ")
			TEXT(
				"stale=%llu depth_capped=%llu samples=%llu calls_per_batch=%llu median_us=%.3f p95_us=%.3f min_us=%.3f"),
		Case.Name, static_cast<unsigned long long>(Case.Request.Actions.size()), GetStatusLabel(Baseline.Status),
		static_cast<unsigned long long>(Baseline.StepCount), static_cast<unsigned long long>(Baseline.TotalCost),
		static_cast<unsigned long long>(Baseline.Counters.AdmittedNodes),
		static_cast<unsigned long long>(Baseline.Counters.ExpandedNodes),
		static_cast<unsigned long long>(Baseline.Counters.CostPrunedTransitions),
		static_cast<unsigned long long>(Baseline.Counters.StaleNodesPopped),
		static_cast<unsigned long long>(Baseline.Counters.DepthCappedNodes),
		static_cast<unsigned long long>(SampleCount), static_cast<unsigned long long>(CallsPerBatch),
		Samples[SampleCount / 2], Samples[P95Index], Samples.front()));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGoapBenchmarkTest, "NexusAI.Performance.GOAP.Baseline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

bool FGoapBenchmarkTest::RunTest(const FString&)
{
	const FGoapBenchmarkFixture Fixture;
	for (const FGoapBenchmarkCase& Case : Fixture.MakeCases())
	{
		FGoapBenchmarkRunner::RunCase(*this, Case);
	}
	return true;
}
}

#endif
