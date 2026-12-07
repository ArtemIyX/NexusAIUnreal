#include "SchedulerBenchmarkInputs.h"
#include "SchedulerBenchmarkMeasurements.h"
#include "SchedulerBenchmarkOptions.h"
#include "Scheduler/Scheduler.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <ratio>
#include <span>
#include <string_view>

namespace Nexus::Scheduler::Tests
{
class FSchedulerBenchmark final
{
public:
	[[nodiscard]] static bool Run(const FSchedulerBenchmarkOptions& Options);

private:
	using FClock = std::chrono::steady_clock;
	static constexpr std::size_t TrialCount = 7;

	[[nodiscard]] static bool RunCase(
		ESchedulerBenchmarkWorkload Workload, FSchedulerCount RequestCount, const FSchedulerBenchmarkOptions& Options);
	[[nodiscard]] static bool RunTrial(const FSchedulerBenchmarkInputs& Inputs, const FSchedulerConfig& Config,
		FSchedulerBenchmarkMeasurements& Measurements, FSchedulerBenchmarkStats& Stats);
	static void Record(
		const FSchedulerTickResult& Result, const FSchedulerTickOutput& Output, FSchedulerBenchmarkStats& Stats);
	static void Fold(FSchedulerBenchmarkStats& Stats, std::uint64_t Value) noexcept;
	static void WriteRow(ESchedulerBenchmarkWorkload Workload, FSchedulerBenchmarkMeasurements& Measurements);
	[[nodiscard]] static const char* Label(ESchedulerBenchmarkWorkload Workload) noexcept;
};

bool FSchedulerBenchmark::Run(const FSchedulerBenchmarkOptions& Options)
{
	constexpr std::array<ESchedulerBenchmarkWorkload, 5> Workloads{ESchedulerBenchmarkWorkload::SparsePeriodic,
		ESchedulerBenchmarkWorkload::MixedSaturation, ESchedulerBenchmarkWorkload::InterruptBursts,
		ESchedulerBenchmarkWorkload::BacklogAging, ESchedulerBenchmarkWorkload::DegradationRecovery};
	constexpr std::array<FSchedulerCount, 3> StandardCounts{128, 1'024, 5'000};
	constexpr std::array<FSchedulerCount, 12> GateCounts{16, 31, 32, 63, 64, 127, 128, 255, 256, 512, 1'024, 5'000};
	const std::span<const FSchedulerCount> RequestCounts = Options.bHasGateSweep
															 ? std::span<const FSchedulerCount>{GateCounts}
															 : std::span<const FSchedulerCount>{StandardCounts};
	std::cout
		<< "workload,request_count,ticks,trials,admitted,deferred,waiting,median_us_per_tick,p95_us_per_tick,checksum\n";
	for (const ESchedulerBenchmarkWorkload Workload : Workloads)
	{
		for (const FSchedulerCount RequestCount : RequestCounts)
		{
			if (!FSchedulerBenchmark::RunCase(Workload, RequestCount, Options))
			{
				std::cerr << "Scheduler benchmark failed for " << FSchedulerBenchmark::Label(Workload) << " with "
						  << RequestCount << " requests\n";
				return false;
			}
		}
	}
	return static_cast<bool>(std::cout);
}

bool FSchedulerBenchmark::RunCase(const ESchedulerBenchmarkWorkload Workload, const FSchedulerCount RequestCount,
	const FSchedulerBenchmarkOptions& Options)
{
	FSchedulerBenchmarkInputs Inputs(Workload, RequestCount);
	if (!Inputs.Prepare(Options.bIsShuffled))
	{
		return false;
	}
	FSchedulerConfig Config = Inputs.MakeConfig();
	Options.Configure(Config);
	FSchedulerBenchmarkMeasurements Measurements;
	Measurements.Decisions.resize(RequestCount);
	Measurements.Microseconds.reserve(TrialCount * Inputs.ReadHistory().size());
	for (std::size_t Trial = 0; Trial < TrialCount; ++Trial)
	{
		FSchedulerBenchmarkStats Stats;
		if (!FSchedulerBenchmark::RunTrial(Inputs, Config, Measurements, Stats))
		{
			return false;
		}
		if (Trial == 0)
		{
			Measurements.Expected = Stats;
		}
		else if (Measurements.Expected != Stats)
		{
			std::cerr << "Trial " << Trial + 1 << " diverged from the first trial\n";
			return false;
		}
	}
	FSchedulerBenchmark::WriteRow(Workload, Measurements);
	return true;
}

bool FSchedulerBenchmark::RunTrial(const FSchedulerBenchmarkInputs& Inputs, const FSchedulerConfig& Config,
	FSchedulerBenchmarkMeasurements& Measurements, FSchedulerBenchmarkStats& Stats)
{
	FScheduler Scheduler;
	if (Scheduler.Initialize(Config) != ESchedulerStatus::Success)
	{
		return false;
	}
	const FSchedulerTickOutput Output = Measurements.ReadOutput();
	for (const FSchedulerBenchmarkTick& Frame : Inputs.ReadHistory())
	{
		const FSchedulerTickInput Input = Frame.ReadInput();
		const FClock::time_point Start = FClock::now();
		const FSchedulerTickResult Result = Scheduler.PlanTick(Input, Output);
		const FClock::time_point Stop = FClock::now();

		if (Result.Status != ESchedulerStatus::Success || Result.DecisionCount != Output.Decisions.size()
			|| Result.SliceSummaryCount != Output.SliceSummaries.size())
		{
			return false;
		}
		Measurements.Microseconds.push_back(std::chrono::duration<double, std::micro>(Stop - Start).count());
		FSchedulerBenchmark::Record(Result, Output, Stats);
		const FSchedulerState State = Scheduler.ReadState();
		FSchedulerBenchmark::Fold(Stats, State.HeadroomStreak);
		FSchedulerBenchmark::Fold(Stats, State.LastSuccessfulTick.value_or(0));
	}
	return true;
}

void FSchedulerBenchmark::Record(
	const FSchedulerTickResult& Result, const FSchedulerTickOutput& Output, FSchedulerBenchmarkStats& Stats)
{
	FSchedulerBenchmark::Fold(Stats, Result.RunCount);
	FSchedulerBenchmark::Fold(Stats, Result.AdmittedGlobalCost);
	FSchedulerBenchmark::Fold(Stats, Result.AppliedLevel);
	FSchedulerBenchmark::Fold(Stats, Result.NextLevel);
	for (const FSchedulerDecision& Decision : Output.Decisions)
	{
		if (Decision.Disposition == ESchedulerDisposition::Run)
		{
			++Stats.Admitted;
		}
		else if (Decision.Disposition == ESchedulerDisposition::WaitingForCadence)
		{
			++Stats.Waiting;
		}
		else
		{
			++Stats.Deferred;
		}
		FSchedulerBenchmark::Fold(Stats, Decision.WorkId);
		FSchedulerBenchmark::Fold(Stats, static_cast<std::uint64_t>(Decision.Disposition));
		FSchedulerBenchmark::Fold(Stats, Decision.RunOrdinal);
		FSchedulerBenchmark::Fold(Stats, Decision.FirstEligibleTick.has_value());
		FSchedulerBenchmark::Fold(Stats, Decision.FirstEligibleTick.value_or(0));
	}
	for (const FSchedulerSliceSummary& Summary : Output.SliceSummaries)
	{
		FSchedulerBenchmark::Fold(Stats, Summary.SliceId);
		FSchedulerBenchmark::Fold(Stats, Summary.AdmittedCost);
	}
}

void FSchedulerBenchmark::Fold(FSchedulerBenchmarkStats& Stats, const std::uint64_t Value) noexcept
{
	constexpr std::uint64_t HashPrime = 1'099'511'628'211ULL;
	Stats.Checksum = (Stats.Checksum ^ Value) * HashPrime;
}

void FSchedulerBenchmark::WriteRow(
	const ESchedulerBenchmarkWorkload Workload, FSchedulerBenchmarkMeasurements& Measurements)
{
	constexpr std::size_t Percentile = 95;
	constexpr std::size_t PercentScale = 100;
	constexpr int DecimalPlaces = 3;
	const std::size_t SampleCount = Measurements.Microseconds.size();
	assert(SampleCount != 0);
	std::ranges::sort(Measurements.Microseconds);
	const std::size_t P95 = (Percentile * SampleCount + PercentScale - 1) / PercentScale - 1;
	const double Median =
		(Measurements.Microseconds[(SampleCount - 1) / 2] + Measurements.Microseconds[SampleCount / 2]) / 2.0;
	const FSchedulerBenchmarkStats& Stats = Measurements.Expected;
	std::cout << FSchedulerBenchmark::Label(Workload) << ',' << Measurements.Decisions.size() << ','
			  << SampleCount / TrialCount << ',' << TrialCount << ',' << Stats.Admitted << ',' << Stats.Deferred << ','
			  << Stats.Waiting << ',' << std::fixed << std::setprecision(DecimalPlaces) << Median << ','
			  << Measurements.Microseconds[P95] << ',' << Stats.Checksum << '\n';
}

const char* FSchedulerBenchmark::Label(const ESchedulerBenchmarkWorkload Workload) noexcept
{
	switch (Workload)
	{
		case ESchedulerBenchmarkWorkload::SparsePeriodic:
			return "sparse_periodic";
		case ESchedulerBenchmarkWorkload::MixedSaturation:
			return "mixed_saturation";
		case ESchedulerBenchmarkWorkload::InterruptBursts:
			return "interrupt_bursts";
		case ESchedulerBenchmarkWorkload::BacklogAging:
			return "backlog_aging";
		case ESchedulerBenchmarkWorkload::DegradationRecovery:
			return "degradation_recovery";
	}
	return "unknown";
}
}

int main(const int ArgCount, char* Arguments[])
{
	using namespace Nexus::Scheduler::Tests;
	FSchedulerBenchmarkOptions Options;
	if (!Options.Parse(ArgCount, Arguments))
	{
		std::cerr << "Usage: SchedulerBenchmark [auto|scalar_fast|avx2|avx512"
					 "[_id|_rank|_both|_sort]] [sorted|shuffled] [standard|gates]\n";
		return EXIT_FAILURE;
	}
	return FSchedulerBenchmark::Run(Options) ? EXIT_SUCCESS : EXIT_FAILURE;
}
