#include "UtilityWorkloadAgent.h"
#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "Utility/Prepared/UtilityEvaluationSchedule.h"
#include "Utility/Prepared/UtilityPreparedProfile.h"
#include "Utility/UtilityEvaluator.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

namespace Nexus::Utility::Tests
{
class FUtilityBenchmark
{
public:
	[[nodiscard]] static bool Run(FUtilityIndex FarCount, bool bBatch);

private:
	using FClock = std::chrono::steady_clock;
	using FAllocationProbe = Nexus::Attention::Tests::FAttentionAllocationProbe;

	static constexpr FUtilityIndex NearCount = 100;
	static constexpr FUtilityTick SimulationHz = 70;
	static constexpr FUtilityTick NearInterval = 10;
	static constexpr FUtilityTick FarInterval = 70;
	static constexpr FUtilityTick WarmupTicks = 2 * SimulationHz;
	static constexpr FUtilityTick SampleTicks = 8 * SimulationHz;

	[[nodiscard]] bool RunFrame(FUtilityTick Tick);
	[[nodiscard]] static double Duration(FClock::time_point Start, FClock::time_point End);
	static void PrintPercentiles(std::span<double> Samples);

	FUtilityWorkloadProfile Workload{true};
	FUtilityPreparedProfile Profile;
	std::vector<FUtilityWorkloadAgent> Agents;
	std::vector<FUtilityEvaluationSchedule> Schedules;
	std::vector<FUtilityIndex> Due;
	std::vector<FUtilityPreparedInput> Packet;
	std::vector<FUtilityResult> Results;
	std::array<double, SampleTicks> EvaluateTimes{};
	std::array<double, SampleTicks> FrameTimes{};
	FUtilityIndex Evaluations = 0;
	std::uint64_t Checksum = 0;
	bool bUseBatch = false;
};

bool FUtilityBenchmark::Run(FUtilityIndex FarCount, bool bBatch)
{
	FUtilityBenchmark Benchmark;
	const FUtilityIndex AgentCount = NearCount + FarCount;
	Benchmark.Agents.resize(AgentCount);
	Benchmark.Schedules.reserve(AgentCount);
	Benchmark.Due.resize(AgentCount);
	Benchmark.Packet.resize(AgentCount);
	Benchmark.Results.resize(AgentCount);
	Benchmark.bUseBatch = bBatch;
	for (FUtilityIndex Index = 0; Index < AgentCount; ++Index)
	{
		Benchmark.Agents[Index].Initialize(Benchmark.Workload, Index, false);
		const FUtilityTick Interval = Index < NearCount ? NearInterval : FarInterval;
		Benchmark.Schedules.emplace_back(0, Interval, Index);
	}
	if (Benchmark.Profile.Prepare(Benchmark.Agents.front().Direct(Benchmark.Workload, false)))
	{
		return false;
	}
	for (FUtilityTick Tick = 0; Tick < WarmupTicks; ++Tick)
	{
		if (!Benchmark.RunFrame(Tick))
		{
			return false;
		}
	}
	const std::size_t Before = FAllocationProbe::GetCount();
	const std::size_t BeforeFallible = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (FUtilityTick Tick = WarmupTicks; Tick < WarmupTicks + SampleTicks; ++Tick)
	{
		if (!Benchmark.RunFrame(Tick))
		{
			return false;
		}
	}
	const std::size_t Allocations = FAllocationProbe::GetCount() - Before;
	std::printf("%s,%zu,%zu,%llu,%llu,%zu,%zu,%llu,%llu,%zu,%zu", bBatch ? "batch" : "scalar",
		NearCount, FarCount, static_cast<unsigned long long>(SimulationHz / NearInterval),
		static_cast<unsigned long long>(SimulationHz / FarInterval), FUtilityWorkloadProfile::CandidateCount,
		FUtilityWorkloadProfile::ConsiderationsPerCandidate, static_cast<unsigned long long>(WarmupTicks),
		static_cast<unsigned long long>(SampleTicks), Benchmark.Evaluations, Allocations);
	PrintPercentiles(Benchmark.EvaluateTimes);
	PrintPercentiles(Benchmark.FrameTimes);
	std::printf(",%llu\n", static_cast<unsigned long long>(Benchmark.Checksum));
	return Allocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == BeforeFallible;
}

bool FUtilityBenchmark::RunFrame(FUtilityTick Tick)
{
	const FClock::time_point Start = FClock::now();
	FUtilityIndex DueCount = 0;
	for (FUtilityIndex Index = 0; Index < Agents.size(); ++Index)
	{
		if (Schedules[Index].IsDue({Tick, true, false}))
		{
			Due[DueCount] = Index;
			Packet[DueCount] = Agents[Index].Prepared(false);
			++DueCount;
		}
	}
	const FClock::time_point BeginEvaluate = FClock::now();
	if (bUseBatch)
	{
		if (!Profile.EvaluateBatch(std::span{Packet}.first(DueCount), std::span{Results}.first(DueCount)))
		{
			return false;
		}
	}
	else
	{
		for (FUtilityIndex Index = 0; Index < DueCount; ++Index)
		{
			Results[Index] = Profile.Evaluate(Packet[Index]);
		}
	}
	const FClock::time_point EndEvaluate = FClock::now();
	for (FUtilityIndex Index = 0; Index < DueCount; ++Index)
	{
		Schedules[Due[Index]].RecordEvaluation(Tick);
		if (Results[Index].Selection)
		{
			Checksum += Results[Index].Selection->Key.OptionId;
		}
	}
	const FClock::time_point End = FClock::now();
	if (Tick >= WarmupTicks)
	{
		const FUtilityTick Sample = Tick - WarmupTicks;
		EvaluateTimes[Sample] = Duration(BeginEvaluate, EndEvaluate);
		FrameTimes[Sample] = Duration(Start, End);
		Evaluations += DueCount;
	}
	return true;
}

double FUtilityBenchmark::Duration(FClock::time_point Start, FClock::time_point End)
{
	return std::chrono::duration<double, std::micro>(End - Start).count();
}

void FUtilityBenchmark::PrintPercentiles(std::span<double> Samples)
{
	std::sort(Samples.begin(), Samples.end());
	for (const FUtilityIndex Percentile : {50, 95, 99})
	{
		constexpr FUtilityIndex PercentScale = 100;
		const FUtilityIndex Index = (Samples.size() * Percentile + PercentScale - 1) / PercentScale - 1;
		std::printf(",%.3f", Samples[Index]);
	}
}
}

int main()
{
	using FBenchmark = Nexus::Utility::Tests::FUtilityBenchmark;
	constexpr Nexus::Utility::FUtilityIndex FarAgentCount = 500;
	std::puts("kernel,near,far,near_hz,far_hz,candidates,considerations,warmup_ticks,timed_ticks,evaluations,"
		"cpp_allocations,evaluator_p50_us,evaluator_p95_us,evaluator_p99_us,decision_p50_us,decision_p95_us,"
		"decision_p99_us,checksum");
	return FBenchmark::Run(0, false) && FBenchmark::Run(0, true)
		&& FBenchmark::Run(FarAgentCount, false) && FBenchmark::Run(FarAgentCount, true) ? 0 : 1;
}
