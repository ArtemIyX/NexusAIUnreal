#include "Htn/HtnPlanner.h"
#include "Htn/HtnDomain.h"
#include "Htn/HtnWorkspace.h"
#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HTN::Tests
{
class FHtnBenchmarkCase
{
public:
	static FHtnBenchmarkCase MakeImmediate();
	static FHtnBenchmarkCase MakeSearchArea();
	static FHtnBenchmarkCase MakeDeep();
	static FHtnBenchmarkCase MakeRejectedGuards();
	static FHtnBenchmarkCase MakeBacktracking();
	static FHtnBenchmarkCase MakeBudget();
	void Measure(FAutomationTestBase& Test) const;

private:
	using FClock = std::chrono::steady_clock;
	static constexpr std::size_t SampleCount = 41;
	static constexpr std::size_t P95Index = (SampleCount * 95 + 99) / 100 - 1;
	static constexpr std::size_t PlansPerSample = 1024;
	using FSamples = std::array<double, SampleCount>;
	using FPrintedCount = unsigned long long;

	explicit FHtnBenchmarkCase(const TCHAR* InLabel);
	static FHtnTaskRef Primitive(FHtnTaskId Index);
	static FHtnTaskRef Compound(FHtnTaskId Index);
	static double NanosecondsSince(FClock::time_point Start);
	FHtnDomainDefinition Definition() const;
	bool MeasurePreparation(FAutomationTestBase& Test, FSamples& Samples) const;
	bool MeasurePlanning(FAutomationTestBase& Test, FSamples& Samples, FHtnResult& Result) const;
	bool ValidateResult(const FHtnResult& Result) const;
	void Report(FAutomationTestBase& Test, FSamples& Preparation, FSamples& Planning, const FHtnResult& Result) const;

	const TCHAR* Label;
	FHtnFactMask AllowedFacts = 0;
	std::vector<FHtnPrimitive> Primitives;
	std::vector<FHtnCompound> Compounds;
	std::vector<FHtnMethod> Methods;
	std::vector<FHtnTaskRef> Subtasks;
	FHtnRequest Request{{EHtnTaskKind::Compound, 0}, 0, {}};
	EHtnStatus ExpectedStatus = EHtnStatus::Found;
	FHtnFactMask ExpectedFacts = 0;
	std::size_t ExpectedSteps = 0;
};

FHtnBenchmarkCase::FHtnBenchmarkCase(const TCHAR* InLabel)
	: Label(InLabel)
{
}

FHtnTaskRef FHtnBenchmarkCase::Primitive(const FHtnTaskId Index)
{
	return {EHtnTaskKind::Primitive, Index};
}

FHtnTaskRef FHtnBenchmarkCase::Compound(const FHtnTaskId Index)
{
	return {EHtnTaskKind::Compound, Index};
}

FHtnBenchmarkCase FHtnBenchmarkCase::MakeImmediate()
{
	FHtnBenchmarkCase Case{TEXT("Immediate")};
	Case.Primitives = {{{}, {}, 0, 0}};
	Case.Request.Root = Primitive(0);
	Case.ExpectedSteps = 1;
	return Case;
}

FHtnBenchmarkCase FHtnBenchmarkCase::MakeSearchArea()
{
	constexpr FHtnFactMask Reserved = 1;
	constexpr FHtnFactMask Radio = 2;
	constexpr FHtnFactMask CheckedIn = 4;
	constexpr FHtnFactMask Access = 8;
	constexpr FHtnFactMask Surveyed = 16;
	constexpr FHtnFactMask Done = 32;

	FHtnBenchmarkCase Case{TEXT("SearchArea")};
	Case.AllowedFacts = Reserved | Radio | CheckedIn | Access | Surveyed | Done;
	Case.Request.InitialFacts = Radio | Access;
	Case.ExpectedFacts = Radio | Access | CheckedIn | Surveyed | Done;
	Case.ExpectedSteps = 5;
	Case.Primitives = {
		{{Radio, 0}, {CheckedIn, 0}, 0, 0},
		{{CheckedIn, 0}, {Reserved, 0}, 1, 0},
		{{Reserved, Access}, {Surveyed, 0}, 2, 0},
		{{Access, Reserved}, {}, 3, 0},
		{{Access | CheckedIn, Reserved}, {Surveyed, 0}, 4, 0},
		{{Surveyed, 0}, {}, 5, 0},
		{{Surveyed, 0}, {Done, 0}, 6, 0},
	};
	Case.Compounds = {{0, 2}, {2, 2}, {4, 2}};
	Case.Methods = {
		{{}, 0, 0, 3},
		{{0, Radio}, 10, 3, 0},
		{{}, 10, 3, 2},
		{{0, Reserved}, 0, 5, 2},
		{{Radio, 0}, 5, 7, 2},
		{{}, 0, 8, 1},
	};
	Case.Subtasks = {
		Primitive(0),
		Compound(1),
		Compound(2),
		Primitive(1),
		Primitive(2),
		Primitive(3),
		Primitive(4),
		Primitive(5),
		Primitive(6),
	};
	return Case;
}

FHtnBenchmarkCase FHtnBenchmarkCase::MakeDeep()
{
	FHtnBenchmarkCase Case{TEXT("Deep")};
	constexpr FHtnDepth CompoundCount = HtnHardMaxDepth - 1;
	Case.Primitives = {{{}, {}, 0, 0}};
	Case.Compounds.reserve(CompoundCount);
	Case.Methods.reserve(CompoundCount);
	Case.Subtasks.reserve(CompoundCount);
	for (FHtnIndex Index = 0; Index < CompoundCount; ++Index)
	{
		Case.Compounds.push_back({Index, 1});
		Case.Methods.push_back({{}, 0, Index, 1});
		Case.Subtasks.push_back(Index + 1 == CompoundCount ? Primitive(0) : Compound(Index + 1));
	}
	Case.ExpectedSteps = 1;
	return Case;
}

FHtnBenchmarkCase FHtnBenchmarkCase::MakeRejectedGuards()
{
	constexpr FHtnIndex RejectedCount = 64;
	FHtnBenchmarkCase Case{TEXT("RejectedGuards")};
	Case.AllowedFacts = 1;
	Case.Compounds = {{0, RejectedCount + 1}};
	Case.Methods.assign(RejectedCount, {{1, 0}, 1, 0, 0});
	Case.Methods.push_back({});
	return Case;
}

FHtnBenchmarkCase FHtnBenchmarkCase::MakeBacktracking()
{
	constexpr FHtnIndex ChoiceCount = 8;
	constexpr FHtnFactMask Required = 1;
	FHtnBenchmarkCase Case{TEXT("HeavyBacktracking")};
	Case.AllowedFacts = Required;
	Case.ExpectedStatus = EHtnStatus::NoPlan;
	Case.Request.Limits.MaxOperations = 4096;
	Case.Primitives = {{{}, {}, 0, 0}, {{Required, 0}, {}, 1, 0}};
	Case.Compounds = {{0, 1}, {1, 2}};
	Case.Methods = {{{}, 0, 0, ChoiceCount + 1}, {{}, 1, ChoiceCount + 1, 1}, {{}, 0, ChoiceCount + 1, 1}};
	Case.Subtasks.assign(ChoiceCount, Compound(1));
	Case.Subtasks.push_back(Primitive(1));
	Case.Subtasks.push_back(Primitive(0));
	return Case;
}

FHtnBenchmarkCase FHtnBenchmarkCase::MakeBudget()
{
	FHtnBenchmarkCase Case = MakeBacktracking();
	Case.Label = TEXT("BudgetExhaustion");
	Case.ExpectedStatus = EHtnStatus::BudgetExceeded;
	Case.Request.Limits.MaxOperations = HtnDefaultMaxOperations;
	return Case;
}

FHtnDomainDefinition FHtnBenchmarkCase::Definition() const
{
	return {AllowedFacts, Primitives, Compounds, Methods, Subtasks};
}

double FHtnBenchmarkCase::NanosecondsSince(const FClock::time_point Start)
{
	return std::chrono::duration<double, std::nano>(FClock::now() - Start).count();
}

bool FHtnBenchmarkCase::MeasurePreparation(FAutomationTestBase& Test, FSamples& Samples) const
{
	const FHtnDomainDefinition Input = Definition();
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

bool FHtnBenchmarkCase::ValidateResult(const FHtnResult& Result) const
{
	if (Result.Status != ExpectedStatus)
	{
		return false;
	}
	if (ExpectedStatus == EHtnStatus::Found)
	{
		return Result.FinalFacts == ExpectedFacts && Result.StepCount == ExpectedSteps;
	}
	return ExpectedStatus != EHtnStatus::BudgetExceeded || Result.Stats.Operations == Request.Limits.MaxOperations;
}

bool FHtnBenchmarkCase::MeasurePlanning(FAutomationTestBase& Test, FSamples& Samples, FHtnResult& Result) const
{
	FHtnDomain Domain;
	if (!Test.TestTrue(
			TEXT("Prepare planning workload"), Domain.Prepare(Definition()).Error == EHtnValidationError::None))
	{
		return false;
	}

	FHtnWorkspace Workspace{{64, 32, 32, 32}};
	std::array<FHtnPlanStep, 32> Steps{};
	std::array<FHtnMethodTraceEntry, 32> Trace{};
	const FHtnPlanOutput Output{Steps, Trace};
	Result = FHtnPlanner::Plan(Domain, Request, Workspace, Output);
	if (!Test.TestTrue(TEXT("Planning warmup result"), ValidateResult(Result)))
	{
		return false;
	}
	for (double& Sample : Samples)
	{
		FHtnOperationCount Operations = 0;
		const FClock::time_point Start = FClock::now();
		for (std::size_t Iteration = 0; Iteration < PlansPerSample; ++Iteration)
		{
			const FHtnResult Current = FHtnPlanner::Plan(Domain, Request, Workspace, Output);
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
		Label, static_cast<FPrintedCount>(Primitives.size()), static_cast<FPrintedCount>(Compounds.size()),
		static_cast<FPrintedCount>(Methods.size()), static_cast<FPrintedCount>(Subtasks.size()),
		Preparation[SampleCount / 2], Preparation[P95Index], Planning[SampleCount / 2], Planning[P95Index],
		static_cast<FPrintedCount>(Stats.Operations), static_cast<FPrintedCount>(Stats.Backtracks),
		static_cast<FPrintedCount>(Stats.PeakAgendaNodes), static_cast<FPrintedCount>(Stats.PeakChoices),
		static_cast<FPrintedCount>(Stats.PeakSteps), static_cast<FPrintedCount>(Stats.PeakTraceEntries)));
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
	FHtnBenchmarkCase::MakeImmediate().Measure(*this);
	FHtnBenchmarkCase::MakeSearchArea().Measure(*this);
	FHtnBenchmarkCase::MakeDeep().Measure(*this);
	FHtnBenchmarkCase::MakeRejectedGuards().Measure(*this);
	FHtnBenchmarkCase::MakeBacktracking().Measure(*this);
	FHtnBenchmarkCase::MakeBudget().Measure(*this);
	return true;
}
}

#endif
