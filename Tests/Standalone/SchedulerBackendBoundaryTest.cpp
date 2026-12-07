#include "SchedulerBackendBoundaryTest.h"
#include "SchedulerBenchmarkOptions.h"
#include "SchedulerReferenceModel.h"
#include "SchedulerReferencePlan.h"
#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"

#include <array>
#include <cstddef>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace Nexus::Scheduler::Tests
{
bool FSchedulerBackendBoundaryTest::Run(const FSchedulerBenchmarkOptions& Options)
{
	constexpr FSchedulerWorkId MaximumId = (std::numeric_limits<FSchedulerWorkId>::max)();
	constexpr FSchedulerWorkId DenseGap = 2;
	constexpr FSchedulerWorkId WideGap = MaximumId / (OrderRequestCount - 1);
	constexpr FSchedulerWorkId WideRankGap = MaximumId / (RankRequestCount - 1);
	return FSchedulerBackendBoundaryTest::RunBudgetBoundary(Options)
		&& FSchedulerBackendBoundaryTest::RunWorkOrder(Options, DenseGap)
		&& FSchedulerBackendBoundaryTest::RunWorkOrder(Options, WideGap)
		&& FSchedulerBackendBoundaryTest::RunCanonicalRanking(Options, DenseGap, false)
		&& FSchedulerBackendBoundaryTest::RunCanonicalRanking(Options, DenseGap, true)
		&& FSchedulerBackendBoundaryTest::RunCanonicalRanking(Options, WideRankGap, true)
		&& FSchedulerBackendBoundaryTest::RunExhaustion(Options, true)
		&& FSchedulerBackendBoundaryTest::RunExhaustion(Options, false)
		&& FSchedulerBackendBoundaryTest::RunScratchReuse(Options);
}

bool FSchedulerBackendBoundaryTest::RunBudgetBoundary(const FSchedulerBenchmarkOptions& Options)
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

bool FSchedulerBackendBoundaryTest::RunWorkOrder(
	const FSchedulerBenchmarkOptions& Options, const FSchedulerWorkId IdGap)
{
	using EStatus = ESchedulerStatus;
	using EDisposition = ESchedulerDisposition;
	constexpr FSchedulerWorkId MaximumId = (std::numeric_limits<FSchedulerWorkId>::max)();
	constexpr FSchedulerSliceId Slice = 1;
	constexpr FSchedulerSliceId UnknownSlice = 2;
	constexpr FSchedulerCount Step = 7;
	constexpr FSchedulerCount DuplicatePosition = OrderRequestCount / 2;
	constexpr FSchedulerDecision UntouchedDecision{99, EDisposition::Run, {}, 123};
	constexpr FSchedulerSliceSummary UntouchedSummary{99, 123, 123};
	const std::array<FSchedulerSliceDefinition, 1> Slices{{{Slice, 1, false, {{true, 1}}}}};
	const std::array<FSchedulerSliceBudget, 1> Budgets{{{Slice, OrderRequestCount}}};
	std::array<FSchedulerRequest, OrderRequestCount> Requests{};
	for (FSchedulerCount Index = 0; Index < OrderRequestCount; ++Index)
	{
		const FSchedulerCount Rank = (Index * Step) % OrderRequestCount;
		Requests[Index] = {MaximumId - Rank * IdGap, 0, Slice, ESchedulerWorkClass::Normal, 0, 1, 1,
			ESchedulerDispatchKind::ExplicitEvent};
	}

	FSchedulerConfig Config{Slices, OrderRequestCount};
	Options.Configure(Config);
	FScheduler Scheduler;
	if (Scheduler.Initialize(Config) != EStatus::Success)
	{
		return false;
	}
	std::array<FSchedulerDecision, OrderRequestCount + 1> Decisions{};
	std::array<FSchedulerSliceSummary, 2> Summaries{};
	Decisions.fill(UntouchedDecision);
	Summaries.fill(UntouchedSummary);
	const FSchedulerTickInput Input{0, Requests, {OrderRequestCount, Budgets}};
	const FSchedulerTickOutput Output{Decisions, Summaries};

	const FSchedulerWorkId Saved = Requests[DuplicatePosition].WorkId;
	Requests[DuplicatePosition].WorkId = Requests.front().WorkId;
	Requests.back().SliceId = UnknownSlice;
	if (Scheduler.PlanTick(Input, Output).Status != EStatus::UnknownSlice)
	{
		return false;
	}
	Requests.back().SliceId = Slice;
	if (Scheduler.PlanTick(Input, Output).Status != EStatus::DuplicateWorkId
		|| Scheduler.ReadState() != FSchedulerState{})
	{
		return false;
	}
	for (const FSchedulerDecision& Decision : Decisions)
	{
		if (Decision != UntouchedDecision)
		{
			return false;
		}
	}
	if (Summaries.front() != UntouchedSummary || Summaries.back() != UntouchedSummary)
	{
		return false;
	}

	Requests[DuplicatePosition].WorkId = Saved;
	const FSchedulerTickResult Result = Scheduler.PlanTick(Input, Output);
	if (Result.Status != EStatus::Success || Result.DecisionCount != OrderRequestCount
		|| Result.RunCount != OrderRequestCount || Result.AdmittedGlobalCost != OrderRequestCount
		|| Result.SliceSummaryCount != Budgets.size())
	{
		return false;
	}
	for (FSchedulerCount Rank = 0; Rank < OrderRequestCount; ++Rank)
	{
		const FSchedulerWorkId Id = MaximumId - (OrderRequestCount - 1 - Rank) * IdGap;
		if (Decisions[Rank] != FSchedulerDecision{Id, EDisposition::Run, {}, Rank})
		{
			return false;
		}
	}
	return Decisions.back() == UntouchedDecision && Summaries.back() == UntouchedSummary
		&& Summaries.front() == FSchedulerSliceSummary{Slice, OrderRequestCount, OrderRequestCount}
		&& Scheduler.ReadState().LastSuccessfulTick == Input.Tick;
}

bool FSchedulerBackendBoundaryTest::RunCanonicalRanking(
	const FSchedulerBenchmarkOptions& Options, const FSchedulerWorkId IdGap, const bool bHasRankVariation)
{
	using EClass = ESchedulerWorkClass;
	constexpr FSchedulerWorkId MaximumId = (std::numeric_limits<FSchedulerWorkId>::max)();
	constexpr FSchedulerTick MaximumTick = (std::numeric_limits<FSchedulerTick>::max)();
	constexpr FSchedulerPriority LowestPriority = (std::numeric_limits<FSchedulerPriority>::min)();
	constexpr FSchedulerPriority HighestPriority = (std::numeric_limits<FSchedulerPriority>::max)();
	constexpr FSchedulerSliceId Slice = 1;
	constexpr FSchedulerCount Step = 9;
	constexpr std::array<FSchedulerTick, 5> Ages{
		0, 0x0200'0000'0000'1001ULL, 0x0200'0000'0000'1000ULL, MaximumTick - 1, MaximumTick - 1'024};
	constexpr std::array<FSchedulerPriority, 5> Priorities{LowestPriority, HighestPriority, 0, -1, 1};
	constexpr std::array<EClass, 3> Classes{EClass::Normal, EClass::Background, EClass::Engaged};
	const std::array<FSchedulerSliceDefinition, 1> Slices{{{Slice, 1, false, {{true, 1}}}}};
	const std::array<FSchedulerSliceBudget, 1> Budgets{{{Slice, RankRequestCount}}};
	std::array<FSchedulerRequest, RankRequestCount> Requests{};
	for (FSchedulerCount Index = 0; Index < RankRequestCount; ++Index)
	{
		const FSchedulerCount Rank = (Index * Step) % RankRequestCount;
		const FSchedulerWorkId Id = MaximumId - (RankRequestCount - 1 - Rank) * IdGap;
		const FSchedulerTick FirstEligibleTick = bHasRankVariation ? Ages[Index % Ages.size()] : Ages.front();
		const FSchedulerPriority Priority =
			bHasRankVariation ? Priorities[(Index / Ages.size()) % Priorities.size()] : HighestPriority;
		const EClass Class =
			bHasRankVariation ? Classes[(Index / (Ages.size() * Priorities.size())) % Classes.size()] : EClass::Normal;
		Requests[Index] = {
			Id, 0, Slice, Class, Priority, 1, 1, ESchedulerDispatchKind::ExplicitEvent, FirstEligibleTick};
	}

	FSchedulerConfig Config{Slices, RankRequestCount, 1};
	Options.Configure(Config);
	return FSchedulerBackendBoundaryTest::MatchReference(Config, {MaximumTick, Requests, {RankRequestCount, Budgets}});
}

bool FSchedulerBackendBoundaryTest::RunExhaustion(
	const FSchedulerBenchmarkOptions& Options, const bool bHasMidProtectedExhaustion)
{
	using EClass = ESchedulerWorkClass;
	constexpr FSchedulerTick Tick = 20;
	constexpr FSchedulerSliceId EnabledSlice = 1;
	constexpr FSchedulerSliceId DisabledSlice = 2;
	constexpr FSchedulerCount Step = 9;
	constexpr FSchedulerCount ManyProtected = 96;
	constexpr FSchedulerCount FewProtected = 2;
	constexpr FSchedulerCount RegularStart = 224;
	constexpr FSchedulerCount DisabledStart = 304;
	constexpr FSchedulerBudgetUnits GlobalCapacity = 5;
	constexpr FSchedulerBudgetUnits SliceCapacity = 13;
	const FSchedulerCount ProtectedCount = bHasMidProtectedExhaustion ? ManyProtected : FewProtected;
	const std::array<FSchedulerSliceDefinition, 2> Slices{
		{{EnabledSlice, 1, false, {{true, 1}, {true, 1}}}, {DisabledSlice, 1, false, {{true, 1}, {false, 1}}}}};
	const std::array<FSchedulerSliceBudget, 2> Budgets{{{EnabledSlice, SliceCapacity}, {DisabledSlice, SliceCapacity}}};
	std::array<FSchedulerRequest, RankRequestCount> Requests{};
	for (FSchedulerCount Index = 0; Index < RankRequestCount; ++Index)
	{
		const FSchedulerCount Rank = (Index * Step) % RankRequestCount;
		const FSchedulerSliceId Slice = Rank < DisabledStart ? EnabledSlice : DisabledSlice;
		const EClass Class = Rank < ProtectedCount ? EClass::Emergency : EClass::Normal;
		const std::optional<FSchedulerTick> Backlog =
			Rank < RegularStart ? std::optional<FSchedulerTick>{0} : std::nullopt;
		// Each case rejects one ranked request on the remaining budget before a cheaper request exhausts it.
		const FSchedulerBudgetUnits ProtectedCost = Rank < 2 ? 3 : (Rank == 2 ? 2 : 1);
		const FSchedulerBudgetUnits AgedCost = Rank == 2 ? 4 : (Rank == 3 ? 3 : 1);
		const FSchedulerBudgetUnits Cost = bHasMidProtectedExhaustion ? ProtectedCost : AgedCost;
		Requests[Index] = {
			Rank + FSchedulerWorkId{1}, 0, Slice, Class, 0, Cost, Cost, ESchedulerDispatchKind::ExplicitEvent, Backlog};
	}

	FSchedulerConfig Config{Slices, RankRequestCount, 1};
	Config.Degradation.LevelCount = 2;
	Options.Configure(Config);
	return FSchedulerBackendBoundaryTest::MatchReference(Config, {Tick, Requests, {GlobalCapacity, Budgets}}, true);
}

bool FSchedulerBackendBoundaryTest::RunScratchReuse(const FSchedulerBenchmarkOptions& Options)
{
	using EStatus = ESchedulerStatus;
	using EClass = ESchedulerWorkClass;
	using EKind = ESchedulerDispatchKind;
	using EDecision = ESchedulerDisposition;
	constexpr FSchedulerSliceId Slice = 0;
	constexpr FSchedulerSliceId UnknownSlice = 1;
	constexpr FSchedulerTick Cadence = 2;
	constexpr FSchedulerPressure Entry{
		FSchedulerDegradationConfig::DefaultEnterPermille, FSchedulerDegradationConfig::PermilleScale};
	constexpr FSchedulerDecision Sentinel{999, EDecision::Run, {}, 123};
	const std::array<FSchedulerSliceDefinition, 1> Slices{
		{{Slice, Cadence, false, {{true, Cadence}, {true, Cadence}}}}};
	const std::array<FSchedulerSliceBudget, 1> Budgets{{{Slice, RankRequestCount}}};
	std::array<FSchedulerRequest, RankRequestCount> Requests{};
	for (FSchedulerCount Index = 0; Index < RankRequestCount; ++Index)
	{
		Requests[Index] = {RankRequestCount - Index, 0, Slice, EClass::Normal, 0, 1, 1, EKind::ExplicitEvent};
	}

	FSchedulerConfig Config{Slices, RankRequestCount, 1};
	Config.Degradation.LevelCount = 2;
	Options.Configure(Config);
	FScheduler Scheduler;
	if (Scheduler.Initialize(Config) != EStatus::Success)
	{
		return false;
	}
	std::array<FSchedulerDecision, RankRequestCount + 1> Decisions{};
	Decisions.back() = Sentinel;
	std::array<FSchedulerSliceSummary, 1> Summaries{};
	const FSchedulerTickOutput Output{Decisions, Summaries};
	FSchedulerTickInput Large{0, Requests, {RankRequestCount, Budgets}, Entry};
	const FSchedulerTickResult Warm = Scheduler.PlanTick(Large, Output);
	if (Warm.Status != EStatus::Success || Warm.RunCount != RankRequestCount || Warm.NextLevel != 1
		|| Decisions.back() != Sentinel)
	{
		return false;
	}
	const FSchedulerState Committed = Scheduler.ReadState();
	FScheduler Copied(Scheduler);
	FScheduler Assigned;
	Assigned = Scheduler;
	if (Copied.ReadState() != Committed || Assigned.ReadState() != Committed
		|| Copied.ReadBackend() != Scheduler.ReadBackend() || Assigned.ReadBackend() != Scheduler.ReadBackend())
	{
		return false;
	}

	FSchedulerConfig Invalid = Config;
	Invalid.Degradation.RecoveryTicks = 0;
	if (Scheduler.Initialize(Invalid) != EStatus::InvalidDegradation || Scheduler.ReadState() != Committed)
	{
		return false;
	}
	const std::array<FSchedulerDecision, RankRequestCount + 1> PreviousDecisions = Decisions;
	const std::array<FSchedulerSliceSummary, 1> PreviousSummaries = Summaries;
	Large.Tick = 1;
	Requests[1].WorkId = Requests.front().WorkId;
	Requests.back().SliceId = UnknownSlice;
	if (Scheduler.PlanTick(Large, Output).Status != EStatus::UnknownSlice || Decisions != PreviousDecisions
		|| Summaries != PreviousSummaries || Scheduler.ReadState() != Committed)
	{
		return false;
	}
	Requests.back().SliceId = Slice;
	if (Scheduler.PlanTick(Large, Output).Status != EStatus::DuplicateWorkId || Decisions != PreviousDecisions
		|| Summaries != PreviousSummaries || Scheduler.ReadState() != Committed)
	{
		return false;
	}

	constexpr FSchedulerCount ShortCount = 2;
	const std::array<FSchedulerRequest, ShortCount> ShortRequests{
		{{2, 0, Slice, EClass::Normal, 0, 1, 1, EKind::ExplicitEvent},
			{1, 0, Slice, EClass::Normal, 0, 1, 1, EKind::Periodic}}};
	FSchedulerTickInput Short{1, ShortRequests, {0, Budgets}};
	const FSchedulerTickResult Shrunk = Scheduler.PlanTick(Short, Output);
	if (Shrunk.Status != EStatus::Success || Shrunk.DecisionCount != ShortRequests.size() || Shrunk.RunCount != 0
		|| Decisions[0] != FSchedulerDecision{1, EDecision::WaitingForCadence}
		|| Decisions[1] != FSchedulerDecision{2, EDecision::BudgetDeferred, Short.Tick}
		|| Decisions[2] != PreviousDecisions[2] || Decisions.back() != Sentinel)
	{
		return false;
	}

	std::array<FSchedulerDecision, ShortCount> ReplayDecisions{};
	std::array<FSchedulerSliceSummary, 1> ReplaySummaries{};
	const FSchedulerTickOutput ReplayOutput{ReplayDecisions, ReplaySummaries};
	if (Copied.PlanTick(Short, ReplayOutput) != Shrunk || ReplayDecisions[0] != Decisions[0]
		|| ReplayDecisions[1] != Decisions[1] || ReplaySummaries != Summaries
		|| Assigned.PlanTick(Short, ReplayOutput) != Shrunk)
	{
		return false;
	}
	FScheduler Moved(std::move(Copied));
	Assigned = std::move(Moved);
	Short.Tick = 2;
	Short.Budget.GlobalCapacity = 1;
	const FSchedulerTickResult Resumed = Assigned.PlanTick(Short, ReplayOutput);
	if (Resumed.Status != EStatus::Success || Resumed.RunCount != 1
		|| ReplayDecisions[0] != FSchedulerDecision{1, EDecision::Run, {}, 0}
		|| ReplayDecisions[1] != FSchedulerDecision{2, EDecision::BudgetDeferred, Short.Tick}
		|| Scheduler.ReadState().LastSuccessfulTick != FSchedulerTick{1})
	{
		return false;
	}

	FSchedulerConfig EmptyConfig;
	Options.Configure(EmptyConfig);
	const FSchedulerDecision BeforeEmpty = Decisions[0];
	return Scheduler.Initialize(EmptyConfig) == EStatus::Success && Scheduler.ReadState() == FSchedulerState{}
		&& Scheduler.PlanTick({}, Output).Status == EStatus::Success && Decisions[0] == BeforeEmpty
		&& Assigned.ReadState().LastSuccessfulTick == Short.Tick;
}

bool FSchedulerBackendBoundaryTest::MatchReference(
	const FSchedulerConfig& Config, const FSchedulerTickInput& Input, const bool bNeedsWarmup)
{
	FScheduler Scheduler;
	if (Scheduler.Initialize(Config) != ESchedulerStatus::Success)
	{
		return false;
	}
	FSchedulerReferenceModel Reference(Config);
	std::vector<FSchedulerSliceSummary> Summaries(Config.Slices.size());
	if (bNeedsWarmup)
	{
		constexpr FSchedulerPressure Entry{
			FSchedulerDegradationConfig::DefaultEnterPermille, FSchedulerDegradationConfig::PermilleScale};
		const FSchedulerTickInput Warmup{0, {}, {0, Input.Budget.SliceBudgets}, Entry};
		const FSchedulerReferencePlan ExpectedWarmup = Reference.Evaluate(Warmup);
		if (Scheduler.PlanTick(Warmup, {{}, Summaries}) != ExpectedWarmup.Result
			|| Scheduler.ReadState() != ExpectedWarmup.State)
		{
			return false;
		}
	}

	const FSchedulerReferencePlan Expected = Reference.Evaluate(Input);
	std::vector<FSchedulerDecision> Decisions(Input.Requests.size());
	if (Scheduler.PlanTick(Input, {Decisions, Summaries}) != Expected.Result || Scheduler.ReadState() != Expected.State)
	{
		return false;
	}
	std::size_t Index = 0;
	for (const std::pair<const FSchedulerWorkId, FSchedulerDecision>& Item : Expected.Decisions)
	{
		if (Decisions[Index] != Item.second)
		{
			return false;
		}
		++Index;
	}
	Index = 0;
	for (const std::pair<const FSchedulerSliceId, FSchedulerSliceSummary>& Item : Expected.Summaries)
	{
		if (Summaries[Index] != Item.second)
		{
			return false;
		}
		++Index;
	}
	return true;
}
}
