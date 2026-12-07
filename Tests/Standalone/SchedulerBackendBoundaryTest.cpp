#include "SchedulerBackendBoundaryTest.h"
#include "SchedulerBenchmarkOptions.h"
#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"

#include <array>
#include <limits>

namespace Nexus::Scheduler::Tests
{
bool FSchedulerBackendBoundaryTest::Run(const FSchedulerBenchmarkOptions& Options)
{
	using EStatus = ESchedulerStatus;
	using EDisposition = ESchedulerDisposition;
	constexpr FSchedulerCount RequestCount = 65;
	constexpr FSchedulerTick MaximumTick = (std::numeric_limits<FSchedulerTick>::max)();
	constexpr FSchedulerTick Tick = MaximumTick - 1;
	constexpr FSchedulerBudgetUnits MaximumCost = (std::numeric_limits<FSchedulerBudgetUnits>::max)();
	constexpr FSchedulerBudgetUnits Capacity = MaximumCost - 1;
	constexpr FSchedulerBudgetUnits SmallCost = 2;
	constexpr FSchedulerBudgetUnits ProtectedCost = Capacity - SmallCost;
	constexpr FSchedulerWorkId IdBase = FSchedulerWorkId{1} << 63;
	constexpr FSchedulerSliceId Optional = 1;
	constexpr FSchedulerSliceId Protected = 2;
	constexpr FSchedulerSliceId Unknown = 3;
	const std::array<FSchedulerSliceDefinition, 2> Slices{
		{{Optional, 1, false, {{true, 1}}}, {Protected, 1, true, {{true, 1}}}}};
	const std::array<FSchedulerSliceBudget, 2> Budgets{{{Optional, Capacity}, {Protected, Capacity}}};
	std::array<FSchedulerRequest, RequestCount> Requests{};
	for (FSchedulerCount Index = 0; Index < RequestCount; ++Index)
	{
		Requests[Index] = {IdBase + RequestCount - Index, 0, Optional, ESchedulerWorkClass::Normal, 0, SmallCost,
			SmallCost, ESchedulerDispatchKind::ExplicitEvent, Tick - 1};
	}
	Requests[0].SliceId = Protected;
	Requests[0].GlobalCost = MaximumCost;
	Requests[1].SliceId = Protected;
	Requests[1].GlobalCost = ProtectedCost;
	Requests[1].SliceCost = ProtectedCost;
	Requests[2].FirstEligibleTick = 0;
	const FSchedulerTickInput Input{Tick, Requests, {Capacity, Budgets}};
	std::array<FSchedulerDecision, RequestCount> Decisions{};
	std::array<FSchedulerSliceSummary, 2> Summaries{};
	const FSchedulerTickOutput Output{Decisions, Summaries};
	const std::array<FSchedulerDecision, RequestCount> InitialDecisions = Decisions;
	const std::array<FSchedulerSliceSummary, 2> InitialSummaries = Summaries;
	FSchedulerConfig Config{Slices, RequestCount};
	Options.Configure(Config);
	FScheduler Scheduler;
	if (Scheduler.Initialize(Config) != EStatus::Success)
	{
		return false;
	}

	Requests[0].SliceId = Unknown;
	Requests[1].FirstEligibleTick = MaximumTick;
	if (Scheduler.PlanTick(Input, Output).Status != EStatus::UnknownSlice)
	{
		return false;
	}
	Requests[0].SliceId = Protected;
	Requests.back().SliceId = Unknown;
	if (Scheduler.PlanTick(Input, Output).Status != EStatus::InvalidRequest || Decisions != InitialDecisions
		|| Summaries != InitialSummaries || Scheduler.ReadState() != FSchedulerState{})
	{
		return false;
	}

	Requests[1].FirstEligibleTick = Tick - 1;
	Requests.back().SliceId = Optional;
	const FSchedulerTickResult Result = Scheduler.PlanTick(Input, Output);
	return Result.Status == EStatus::Success && Result.AdmittedGlobalCost == Capacity && Result.RunCount == 2
		&& Result.bHasProtectedShortfall && Decisions.front().WorkId == IdBase + 1
		&& Decisions[RequestCount - 2].Disposition == EDisposition::Run && Decisions[RequestCount - 2].RunOrdinal == 0
		&& Decisions[RequestCount - 3].Disposition == EDisposition::Run && Decisions[RequestCount - 3].RunOrdinal == 1
		&& Decisions.back().Disposition == EDisposition::ProtectedBudgetShortfall
		&& Decisions.back().FirstEligibleTick == Tick - 1 && Summaries[0].AdmittedCost == SmallCost
		&& Summaries[1].AdmittedCost == ProtectedCost;
}
}
