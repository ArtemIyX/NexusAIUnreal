#include "HtnBenchmarkWorkload.h"
#include "Htn/HtnDomain.h"
#include "Htn/HtnPlanner.h"
#include "Htn/HtnWorkspace.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>

namespace Nexus::HTN::Tests
{
class FHtnSimdBenchmark
{
public:
	static bool Run();
	static bool TestParity();

private:
	using FClock = std::chrono::steady_clock;
	using FPrinted = unsigned long long;
	static constexpr std::size_t SampleCount = 41;
	static constexpr std::size_t P95Index = (SampleCount * 95 + 99) / 100 - 1;
	static constexpr std::size_t PlansPerSample = 1024;
	static constexpr FHtnIndex MaxWidth = 129;
	static constexpr std::array<FHtnIndex, 6> Widths{4, 8, 16, 32, 64, 128};
	using FSamples = std::array<double, SampleCount>;
	using FOutputSteps = std::array<FHtnPlanStep, 32>;
	using FOutputTrace = std::array<FHtnMethodTraceEntry, 32>;

	static double Elapsed(FClock::time_point Start);
	static void PrintResult(const FHtnResult& Result);
	static bool Measure(const FHtnBenchmarkWorkload& Case);
	static bool MeasurePreparation(const FHtnDomainDefinition& Definition, FSamples& Samples);
	static bool MeasurePlanning(const FHtnBenchmarkWorkload& Case, const FHtnDomain& Domain, FHtnWorkspace& Workspace,
		const FHtnPlanOutput& Output, FSamples& Samples);
	static bool MeasureWidth(FHtnIndex Width);
	static bool PrintParity(const FHtnBenchmarkWorkload& Case, FHtnWorkspace& Workspace, FHtnIndex Rank);
	static void PrintParityResult(const FHtnResult& Result, const FHtnPlanOutput& Output);
};

double FHtnSimdBenchmark::Elapsed(const FClock::time_point Start)
{
	return std::chrono::duration<double, std::nano>(FClock::now() - Start).count();
}

void FHtnSimdBenchmark::PrintResult(const FHtnResult& Result)
{
	const FHtnSearchStats& Stats = Result.Stats;
	std::printf("%u,%u,%zu,%zu,%llu,%u,%u,%zu,%zu,%zu,%zu", static_cast<unsigned>(Result.Status),
		static_cast<unsigned>(Result.Limit), Result.StepCount, Result.TraceCount,
		static_cast<FPrinted>(Result.FinalFacts), Stats.Operations, Stats.Backtracks, Stats.PeakAgendaNodes,
		Stats.PeakChoices, Stats.PeakSteps, Stats.PeakTraceEntries);
}

bool FHtnSimdBenchmark::MeasurePreparation(const FHtnDomainDefinition& Definition, FSamples& Samples)
{
	for (double& Sample : Samples)
	{
		FHtnDomain Domain;
		const FClock::time_point Start = FClock::now();
		const FHtnDiagnostic Diagnostic = Domain.Prepare(Definition);
		Sample = Elapsed(Start);
		if (Diagnostic.Error != EHtnValidationError::None)
		{
			return false;
		}
	}
	std::sort(Samples.begin(), Samples.end());
	return true;
}

bool FHtnSimdBenchmark::MeasurePlanning(const FHtnBenchmarkWorkload& Case, const FHtnDomain& Domain,
	FHtnWorkspace& Workspace, const FHtnPlanOutput& Output, FSamples& Samples)
{
	const FHtnResult Expected = FHtnPlanner::Plan(Domain, Case.Request, Workspace, Output);
	if (!Case.ValidateResult(Expected))
	{
		return false;
	}
	for (double& Sample : Samples)
	{
		FHtnOperationCount Operations = 0;
		const FClock::time_point Start = FClock::now();
		for (std::size_t Iteration = 0; Iteration < PlansPerSample; ++Iteration)
		{
			const FHtnResult Current = FHtnPlanner::Plan(Domain, Case.Request, Workspace, Output);
			Operations += Current.Stats.Operations;
		}
		Sample = Elapsed(Start) / PlansPerSample;
		if (Operations != Expected.Stats.Operations * PlansPerSample)
		{
			return false;
		}
	}
	std::sort(Samples.begin(), Samples.end());
	return true;
}

bool FHtnSimdBenchmark::Measure(const FHtnBenchmarkWorkload& Case)
{
	FHtnDomain Domain;
	FHtnWorkspace Workspace{{64, 32, 32, 32}};
	FOutputSteps Steps{};
	FOutputTrace Trace{};
	const FHtnPlanOutput Output{Steps, Trace};
	const FHtnDomainDefinition Definition = Case.Definition();
	FSamples Preparation{};
	FSamples Planning{};
	if (!MeasurePreparation(Definition, Preparation) || Domain.Prepare(Definition).Error != EHtnValidationError::None
		|| !MeasurePlanning(Case, Domain, Workspace, Output, Planning))
	{
		std::fprintf(stderr, "Benchmark failed for %s\n", Case.Label);
		return false;
	}
	std::printf("%s,%.4f,%.4f,%.4f,%.4f,%zu,", Case.Label, Preparation[SampleCount / 2], Preparation[P95Index],
		Planning[SampleCount / 2], Planning[P95Index], sizeof(FHtnDomain));
	PrintResult(FHtnPlanner::Plan(Domain, Case.Request, Workspace, Output));
	std::putchar('\n');
	return true;
}

bool FHtnSimdBenchmark::MeasureWidth(const FHtnIndex Width)
{
	const std::string Label = "Wide" + std::to_string(Width);
	const std::string Early = Label + "Early";
	const std::string Late = Label + "Late";
	const std::string Absent = Label + "Absent";
	return Measure(FHtnBenchmarkWorkload::MakeWide(Early.c_str(), Width, 0, false))
		&& Measure(FHtnBenchmarkWorkload::MakeWide(Late.c_str(), Width, Width - 1, false))
		&& Measure(FHtnBenchmarkWorkload::MakeWide(Absent.c_str(), Width, Width, false));
}

bool FHtnSimdBenchmark::Run()
{
	std::puts("workload,prepare_median_ns,prepare_p95_ns,plan_median_ns,plan_p95_ns,domain_size,status,limit,"
			  "steps,trace,final_facts,operations,backtracks,peak_agenda,peak_choices,peak_steps,peak_trace");
	if (!Measure(FHtnBenchmarkWorkload::MakeImmediate()) || !Measure(FHtnBenchmarkWorkload::MakeSearchArea())
		|| !Measure(FHtnBenchmarkWorkload::MakeDeep()) || !Measure(FHtnBenchmarkWorkload::MakeRejectedGuards())
		|| !Measure(FHtnBenchmarkWorkload::MakeBacktracking()) || !Measure(FHtnBenchmarkWorkload::MakeBudget()))
	{
		return false;
	}
	for (const FHtnIndex Width : Widths)
	{
		if (!MeasureWidth(Width))
		{
			return false;
		}
	}
	constexpr FHtnIndex RollbackWidth = 64;
	return Measure(FHtnBenchmarkWorkload::MakeWide("Wide64Rollback", RollbackWidth, RollbackWidth - 1, true));
}

void FHtnSimdBenchmark::PrintParityResult(const FHtnResult& Result, const FHtnPlanOutput& Output)
{
	PrintResult(Result);
	for (const FHtnPlanStep& Step : Output.Steps)
	{
		std::printf(",%u,%u,%u", Step.Primitive, Step.OperatorId, Step.PayloadId);
	}
	for (const FHtnMethodTraceEntry& Entry : Output.Trace)
	{
		std::printf(",%u,%u,%u", Entry.Compound, Entry.Method, Entry.Depth);
	}
	std::putchar('\n');
}

bool FHtnSimdBenchmark::PrintParity(const FHtnBenchmarkWorkload& Case, FHtnWorkspace& Workspace, const FHtnIndex Rank)
{
	FHtnDomain Domain;
	if (Domain.Prepare(Case.Definition()).Error != EHtnValidationError::None)
	{
		return false;
	}
	const FHtnOperationCount Width = Case.Compounds[1].MethodCount;
	const std::array<FHtnOperationCount, 10> Budgets{
		0,
		1,
		2,
		3,
		Rank,
		Rank + 1,
		Rank + 2,
		Width + 1,
		Width + 2,
		HtnDefaultMaxOperations,
	};
	constexpr std::size_t OutputSize = 3;
	constexpr FHtnPlanStep SentinelStep{99, 98, 97};
	constexpr FHtnMethodTraceEntry SentinelEntry{96, 95, 94};
	FHtnRequest Request = Case.Request;
	for (const FHtnOperationCount Budget : Budgets)
	{
		Request.Limits.MaxOperations = Budget;
		std::array<FHtnPlanStep, OutputSize> Steps{SentinelStep, SentinelStep, SentinelStep};
		std::array<FHtnMethodTraceEntry, OutputSize> Trace{SentinelEntry, SentinelEntry, SentinelEntry};
		const FHtnPlanOutput Output{Steps, Trace};
		std::printf("%s,%u,%u,%u,", Case.Label, Width, Rank, Budget);
		PrintParityResult(FHtnPlanner::Plan(Domain, Request, Workspace, Output), Output);
	}
	return true;
}

bool FHtnSimdBenchmark::TestParity()
{
	FHtnWorkspace Workspace{{16, 8, 8, 8}};
	for (FHtnIndex Width = 1; Width <= MaxWidth; ++Width)
	{
		const std::array<FHtnIndex, 4> Ranks{0, Width / 2, Width - 1, Width};
		for (const FHtnIndex Rank : Ranks)
		{
			if (!PrintParity(FHtnBenchmarkWorkload::MakeWide("parity", Width, Rank, false), Workspace, Rank))
			{
				return false;
			}
		}
		if (Width > 1)
		{
			FHtnBenchmarkWorkload Tied = FHtnBenchmarkWorkload::MakeWide("tied", Width, Width - 1, false);
			Tied.Methods[Width - 1].Condition = Tied.Methods[Width].Condition;
			Tied.Methods[Width - 1].Priority = std::numeric_limits<FHtnPriority>::max();
			Tied.Methods[Width].Priority = std::numeric_limits<FHtnPriority>::max();
			if (!PrintParity(Tied, Workspace, 0)
				|| !PrintParity(
					FHtnBenchmarkWorkload::MakeWide("rollback", Width, Width - 1, true), Workspace, Width - 1))
			{
				return false;
			}
		}
	}
	return true;
}
}

int main(const int Argc, const char* const* Argv)
{
	if (Argc == 2 && std::strcmp(Argv[1], "--parity") == 0)
	{
		return Nexus::HTN::Tests::FHtnSimdBenchmark::TestParity() ? EXIT_SUCCESS : EXIT_FAILURE;
	}
	return Nexus::HTN::Tests::FHtnSimdBenchmark::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
