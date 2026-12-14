#include "SchedulerReferenceModel.h"
#include "SchedulerBackendBoundaryTest.h"
#include "SchedulerBenchmarkOptions.h"
#include "SchedulerReferenceObservation.h"
#include "SchedulerReferencePlan.h"
#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <random>
#include <utility>
#include <vector>

namespace Nexus::Scheduler::Tests
{
class FSchedulerReferenceTest final
{
public:
	[[nodiscard]] static bool Run(const FSchedulerBenchmarkOptions& Options, FSchedulerCount RequestCount);

private:
	static constexpr std::uint32_t Seed = 0xA108U;
	static constexpr std::uint32_t ScenarioCount = 8;
	static constexpr std::uint32_t TicksPerScenario = 48;
	static constexpr FSchedulerCount SliceCount = 3;
	static constexpr FSchedulerSliceId FirstSlice = 1;
	static constexpr FSchedulerSliceId SecondSlice = 3;
	static constexpr FSchedulerSliceId ThirdSlice = 7;

	FSchedulerReferenceTest(std::uint32_t InScenario, FSchedulerCount RequestCount);
	[[nodiscard]] bool RunScenario(const FSchedulerBenchmarkOptions& Options);
	[[nodiscard]] FSchedulerWorkId ReadIdBase() const noexcept;
	[[nodiscard]] std::uint32_t Roll(std::uint32_t Bound);
	[[nodiscard]] std::vector<FSchedulerRequest> GenerateRequests();
	[[nodiscard]] static std::optional<FSchedulerPressure> PressureAt(std::uint32_t Step);
	void KeepDeferred(const FSchedulerReferencePlan& Plan);
	static void Observe(FScheduler& Scheduler, const FSchedulerTickInput& Input, FSchedulerReferenceObservation& Out);
	[[nodiscard]] bool Compare(const FSchedulerReferencePlan& Expected, const FSchedulerReferenceObservation& Observed,
		const char* Stream) const;
	void PrintContext(const char* Stream) const;
	static void PrintResult(const FSchedulerTickResult& Result, const FSchedulerState& State);
	static void PrintDecision(const FSchedulerDecision& Decision);
	static void PrintSummary(const FSchedulerSliceSummary& Summary);

	std::mt19937 Random;
	std::vector<FSchedulerRequest> Slots;
	std::uint32_t Scenario = 0;
	FSchedulerTick Tick = 0;
};

FSchedulerReferenceTest::FSchedulerReferenceTest(const std::uint32_t InScenario, const FSchedulerCount RequestCount)
	: Random(Seed + InScenario)
	, Slots(RequestCount)
	, Scenario(InScenario)
{
}

bool FSchedulerReferenceTest::Run(const FSchedulerBenchmarkOptions& Options, const FSchedulerCount RequestCount)
{
	for (std::uint32_t Index = 0; Index < ScenarioCount; ++Index)
	{
		FSchedulerReferenceTest Test(Index, RequestCount);
		if (!Test.RunScenario(Options))
		{
			return false;
		}
	}
	return true;
}

bool FSchedulerReferenceTest::RunScenario(const FSchedulerBenchmarkOptions& Options)
{
	const std::array<FSchedulerSliceDefinition, SliceCount> Slices{
		{{ThirdSlice, 3, true, {{true, 3}, {false, 1}, {false, 5}}},
			{SecondSlice, 1, false, {{true, 1}, {true, 2}, {true, 5}}},
			{FirstSlice, 2, false, {{true, 2}, {true, 3}, {false, 4}}}}};
	FSchedulerConfig Config{Slices, static_cast<FSchedulerCount>(Slots.size()), 3};
	Options.Configure(Config);
	Config.Degradation.LevelCount = 3;
	Config.Degradation.RecoveryTicks = 3;

	FScheduler Scalar;
	FScheduler Replay;
	if (Scalar.Initialize(Config) != ESchedulerStatus::Success
		|| Replay.Initialize(Config) != ESchedulerStatus::Success)
	{
		PrintContext("initialize");
		std::cerr << "valid configuration rejected\n";
		return false;
	}
	FSchedulerReferenceModel Reference(Config);
	FSchedulerReferenceObservation Observed;
	Observed.Decisions.resize(Slots.size());
	Observed.Summaries.resize(SliceCount);
	FSchedulerReferenceObservation Replayed = Observed;
	for (std::uint32_t Step = 0; Step < TicksPerScenario; ++Step)
	{
		if (Step != 0)
		{
			constexpr std::uint32_t JumpInterval = 11;
			Tick += Step % JumpInterval == 0 ? 2 : 1;
		}
		const std::vector<FSchedulerRequest> Requests = GenerateRequests();
		std::array<FSchedulerSliceBudget, SliceCount> Budgets{
			{{SecondSlice, Roll(14)}, {ThirdSlice, Roll(14)}, {FirstSlice, Roll(14)}}};
		FSchedulerTickInput Input{Tick, Requests, {Roll(25), Budgets}, FSchedulerReferenceTest::PressureAt(Step)};
		const FSchedulerReferencePlan Expected = Reference.Evaluate(Input);
		FSchedulerReferenceTest::Observe(Scalar, Input, Observed);
		if (!Compare(Expected, Observed, "canonical"))
		{
			return false;
		}

		std::vector<FSchedulerRequest> Permuted(Requests.rbegin(), Requests.rend());
		if (Permuted.size() > 1)
		{
			std::rotate(Permuted.begin(), Permuted.begin() + 1, Permuted.end());
		}
		std::reverse(Budgets.begin(), Budgets.end());
		Input.Requests = Permuted;
		FSchedulerReferenceTest::Observe(Replay, Input, Replayed);
		if (!Compare(Expected, Replayed, "permuted"))
		{
			return false;
		}
		KeepDeferred(Expected);
	}
	return true;
}

std::uint32_t FSchedulerReferenceTest::Roll(const std::uint32_t Bound)
{
	return static_cast<std::uint32_t>(Random() % Bound);
}

FSchedulerWorkId FSchedulerReferenceTest::ReadIdBase() const noexcept
{
	constexpr FSchedulerWorkId HighBit = FSchedulerWorkId{1} << 63;
	return Scenario % 2 == 0 ? 0 : HighBit - Slots.size() / 2;
}

std::vector<FSchedulerRequest> FSchedulerReferenceTest::GenerateRequests()
{
	constexpr std::uint32_t ClassCount = static_cast<std::uint32_t>(ESchedulerWorkClass::Background) + 1;
	constexpr std::array<FSchedulerSliceId, SliceCount> SliceIds{FirstSlice, SecondSlice, ThirdSlice};
	std::vector<FSchedulerRequest> Requests;
	Requests.reserve(Slots.size());
	for (FSchedulerCount Index = 0; Index < Slots.size(); ++Index)
	{
		FSchedulerRequest& Slot = Slots[Index];
		if (!Slot.FirstEligibleTick)
		{
			if (Roll(6) == 0)
			{
				continue;
			}
			Slot = {ReadIdBase() + Index + FSchedulerWorkId{1}, Roll(64), SliceIds[Roll(SliceCount)],
				static_cast<ESchedulerWorkClass>(Roll(ClassCount)), static_cast<FSchedulerPriority>(Roll(7)) - 3,
				1 + Roll(8), 1 + Roll(6),
				Roll(4) == 0 ? ESchedulerDispatchKind::ExplicitEvent : ESchedulerDispatchKind::Periodic};
		}
		Requests.push_back(Slot);
	}
	return Requests;
}

std::optional<FSchedulerPressure> FSchedulerReferenceTest::PressureAt(const std::uint32_t Step)
{
	constexpr FSchedulerPressure Overload{950, 1'000};
	constexpr FSchedulerPressure Recovery{850, 1'000};
	constexpr FSchedulerPressure FractionAboveRecovery{851, 1'001};
	constexpr FSchedulerPressure Light{0, 1'000};
	constexpr std::array<std::optional<FSchedulerPressure>, 12> Samples{Overload, Overload, Overload, std::nullopt,
		Recovery, Recovery, Recovery, Recovery, Recovery, FractionAboveRecovery, Light, std::nullopt};
	return Samples[Step % Samples.size()];
}

void FSchedulerReferenceTest::KeepDeferred(const FSchedulerReferencePlan& Plan)
{
	for (const std::pair<const FSchedulerWorkId, FSchedulerDecision>& Item : Plan.Decisions)
	{
		Slots[static_cast<std::size_t>(Item.first - ReadIdBase() - 1)].FirstEligibleTick =
			Item.second.FirstEligibleTick;
	}
}

void FSchedulerReferenceTest::Observe(
	FScheduler& Scheduler, const FSchedulerTickInput& Input, FSchedulerReferenceObservation& Out)
{
	Out.Result = Scheduler.PlanTick(Input, {Out.Decisions, Out.Summaries});
	Out.State = Scheduler.ReadState();
}

bool FSchedulerReferenceTest::Compare(
	const FSchedulerReferencePlan& Expected, const FSchedulerReferenceObservation& Observed, const char* Stream) const
{
	if (Expected.Result != Observed.Result || Expected.State != Observed.State)
	{
		PrintContext(Stream);
		std::cerr << "result/state expected ";
		FSchedulerReferenceTest::PrintResult(Expected.Result, Expected.State);
		std::cerr << " but saw ";
		FSchedulerReferenceTest::PrintResult(Observed.Result, Observed.State);
		std::cerr << '\n';
		return false;
	}
	std::size_t Index = 0;
	for (const std::pair<const FSchedulerWorkId, FSchedulerDecision>& Item : Expected.Decisions)
	{
		const FSchedulerDecision& Seen = Observed.Decisions[Index];
		if (Item.second != Seen)
		{
			PrintContext(Stream);
			std::cerr << "decision index " << Index << " expected ";
			FSchedulerReferenceTest::PrintDecision(Item.second);
			std::cerr << " but saw ";
			FSchedulerReferenceTest::PrintDecision(Seen);
			std::cerr << '\n';
			return false;
		}
		++Index;
	}
	Index = 0;
	for (const std::pair<const FSchedulerSliceId, FSchedulerSliceSummary>& Item : Expected.Summaries)
	{
		const FSchedulerSliceSummary& Seen = Observed.Summaries[Index];
		if (Item.second != Seen)
		{
			PrintContext(Stream);
			std::cerr << "slice index " << Index << " expected ";
			FSchedulerReferenceTest::PrintSummary(Item.second);
			std::cerr << " but saw ";
			FSchedulerReferenceTest::PrintSummary(Seen);
			std::cerr << '\n';
			return false;
		}
		++Index;
	}
	return true;
}

void FSchedulerReferenceTest::PrintContext(const char* Stream) const
{
	std::cerr << "Scheduler reference seed=" << Seed + Scenario << " scenario=" << Scenario << " tick=" << Tick
			  << " input=" << Stream << ' ';
}

void FSchedulerReferenceTest::PrintResult(const FSchedulerTickResult& Result, const FSchedulerState& State)
{
	std::cerr << "{status=" << static_cast<unsigned>(Result.Status) << " decisions=" << Result.DecisionCount
			  << " slices=" << Result.SliceSummaryCount << " runs=" << Result.RunCount
			  << " global=" << Result.AdmittedGlobalCost << " protected_shortfall=" << Result.bHasProtectedShortfall
			  << " applied=" << static_cast<unsigned>(Result.AppliedLevel)
			  << " next=" << static_cast<unsigned>(Result.NextLevel)
			  << " state_level=" << static_cast<unsigned>(State.ActiveLevel) << " headroom=" << State.HeadroomStreak
			  << " last_tick=";
	if (State.LastSuccessfulTick)
	{
		std::cerr << *State.LastSuccessfulTick;
	}
	else
	{
		std::cerr << "unset";
	}
	std::cerr << '}';
}

void FSchedulerReferenceTest::PrintDecision(const FSchedulerDecision& Decision)
{
	std::cerr << "{work=" << Decision.WorkId << " disposition=" << static_cast<unsigned>(Decision.Disposition)
			  << " ordinal=" << Decision.RunOrdinal << " backlog=";
	if (Decision.FirstEligibleTick)
	{
		std::cerr << *Decision.FirstEligibleTick;
	}
	else
	{
		std::cerr << "unset";
	}
	std::cerr << '}';
}

void FSchedulerReferenceTest::PrintSummary(const FSchedulerSliceSummary& Summary)
{
	std::cerr << "{slice=" << Summary.SliceId << " capacity=" << Summary.Capacity
			  << " admitted=" << Summary.AdmittedCost << '}';
}
}

int main(const int ArgCount, char* Arguments[])
{
	using namespace Nexus::Scheduler;
	using namespace Nexus::Scheduler::Tests;
	FSchedulerBenchmarkOptions Options;
	if (ArgCount > 2 || !Options.Parse(ArgCount, Arguments))
	{
		return EXIT_FAILURE;
	}
	constexpr FSchedulerCount SmallCase = 24;
	constexpr FSchedulerCount LargeCase = 521;
	if (!FSchedulerBackendBoundaryTest::Run(Options))
	{
		std::cerr << "Scheduler backend boundary case failed\n";
		return EXIT_FAILURE;
	}
	return FSchedulerReferenceTest::Run(Options, SmallCase) && FSchedulerReferenceTest::Run(Options, LargeCase)
			 ? EXIT_SUCCESS
			 : EXIT_FAILURE;
}
