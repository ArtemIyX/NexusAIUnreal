#include "SchedulerBenchmarkInputs.h"
#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace Nexus::Scheduler::Tests
{
FSchedulerBenchmarkInputs::FSchedulerBenchmarkInputs(
	const ESchedulerBenchmarkWorkload InWorkload, const FSchedulerCount InRequestCount)
	: Workload(InWorkload)
	, RequestCount(InRequestCount)
{
	constexpr FSchedulerTick SparsePeriod = 24;
	constexpr FSchedulerTick Period = 4;
	const FSchedulerTick FirstPeriod = Workload == ESchedulerBenchmarkWorkload::SparsePeriodic ? SparsePeriod : Period;
	for (FSchedulerSliceId Index = 0; Index < Slices.size(); ++Index)
	{
		const FSchedulerTick Base = FirstPeriod + Index;
		const bool bIsProtected = Index == 0 && Workload == ESchedulerBenchmarkWorkload::DegradationRecovery;
		Slices[Index] = {Index + 1, Base, bIsProtected, {{true, Base}, {true, Base * 2}, {Index % 2 == 0, Base * 3}}};
	}
}

FSchedulerConfig FSchedulerBenchmarkInputs::MakeConfig() const noexcept
{
	FSchedulerConfig Config{Slices, RequestCount, AgingWait};
	Config.Degradation.LevelCount = LevelCount;
	return Config;
}

bool FSchedulerBenchmarkInputs::Prepare(const bool bIsShuffled)
{
	FScheduler Warmup;
	if (Warmup.Initialize(MakeConfig()) != ESchedulerStatus::Success)
	{
		return false;
	}
	std::vector<FSchedulerDecision> Decisions(RequestCount);
	std::array<FSchedulerSliceSummary, FSchedulerBenchmarkTick::SliceCount> Summaries{};
	const FSchedulerTickOutput Output{Decisions, Summaries};
	std::vector<FSchedulerRequest> Requests = MakeRequests();
	constexpr std::uint32_t ShuffleSeed = 0xD12E5U;
	std::mt19937 Shuffle(ShuffleSeed);
	History.clear();
	History.reserve(TickCount);
	bool bHasAged = false;
	bool bHasDegraded = false;
	bool bHasRecovered = false;
	for (FSchedulerTick Tick = 0; Tick < TickCount; ++Tick)
	{
		FSchedulerBenchmarkTick Frame = MakeTick(Tick, Requests);
		if (bIsShuffled)
		{
			std::shuffle(Frame.Requests.begin(), Frame.Requests.end(), Shuffle);
		}
		const FSchedulerTickResult Result = Warmup.PlanTick(Frame.ReadInput(), Output);
		if (Result.Status != ESchedulerStatus::Success || Result.DecisionCount != RequestCount)
		{
			return false;
		}
		if (Workload == ESchedulerBenchmarkWorkload::BacklogAging
			&& !FSchedulerBenchmarkInputs::KeepBacklog(Frame.Tick, Decisions, Requests, bHasAged))
		{
			return false;
		}
		bHasDegraded |= Result.AppliedLevel > 0;
		bHasRecovered |= bHasDegraded && Result.AppliedLevel == 0;
		History.push_back(std::move(Frame));
	}
	return (Workload != ESchedulerBenchmarkWorkload::BacklogAging || bHasAged)
		&& (Workload != ESchedulerBenchmarkWorkload::DegradationRecovery || bHasRecovered);
}

std::vector<FSchedulerRequest> FSchedulerBenchmarkInputs::MakeRequests() const
{
	std::mt19937 Random(Seed + static_cast<std::uint32_t>(Workload));
	std::vector<FSchedulerRequest> Requests;
	Requests.reserve(RequestCount);
	constexpr std::uint32_t ClassCount = static_cast<std::uint32_t>(ESchedulerWorkClass::Background) + 1;
	constexpr std::uint32_t OwnerCount = 4'096;
	constexpr std::uint32_t PriorityCount = 9;
	constexpr FSchedulerPriority PriorityCenter = 4;
	constexpr FSchedulerBudgetUnits GlobalCostRange = 8;
	constexpr FSchedulerBudgetUnits SliceCostRange = 6;
	for (FSchedulerWorkId Index = 0; Index < RequestCount; ++Index)
	{
		const FSchedulerCount Class = FSchedulerBenchmarkInputs::Roll(Random, ClassCount);
		ESchedulerWorkClass WorkClass = static_cast<ESchedulerWorkClass>(Class);
		if (Workload != ESchedulerBenchmarkWorkload::MixedSaturation && WorkClass == ESchedulerWorkClass::Emergency)
		{
			WorkClass = ESchedulerWorkClass::Normal;
		}
		const bool bIsEvent = Workload == ESchedulerBenchmarkWorkload::MixedSaturation
						   || Workload == ESchedulerBenchmarkWorkload::BacklogAging;
		Requests.push_back({Index + 1, FSchedulerBenchmarkInputs::Roll(Random, OwnerCount),
			1 + FSchedulerBenchmarkInputs::Roll(Random, FSchedulerBenchmarkTick::SliceCount), WorkClass,
			static_cast<FSchedulerPriority>(FSchedulerBenchmarkInputs::Roll(Random, PriorityCount)) - PriorityCenter,
			1 + FSchedulerBenchmarkInputs::Roll(Random, GlobalCostRange),
			1 + FSchedulerBenchmarkInputs::Roll(Random, SliceCostRange),
			bIsEvent ? ESchedulerDispatchKind::ExplicitEvent : ESchedulerDispatchKind::Periodic});
	}
	return Requests;
}

FSchedulerBenchmarkTick FSchedulerBenchmarkInputs::MakeTick(
	const FSchedulerTick Tick, const std::vector<FSchedulerRequest>& Requests) const
{
	constexpr FSchedulerBudgetUnits SparseCapacityPerRequest = 8;
	constexpr FSchedulerBudgetUnits DenseGlobalDivisor = 2;
	constexpr FSchedulerBudgetUnits DenseSliceDivisor = 4;
	const bool bIsSparse = Workload == ESchedulerBenchmarkWorkload::SparsePeriodic;
	FSchedulerBenchmarkTick Frame;
	Frame.Tick = Tick;
	Frame.Requests = Requests;
	Frame.GlobalCapacity = bIsSparse ? RequestCount * SparseCapacityPerRequest : RequestCount / DenseGlobalDivisor;
	for (std::size_t Index = 0; Index < Frame.SliceBudgets.size(); ++Index)
	{
		const FSchedulerBudgetUnits Capacity = bIsSparse ? Frame.GlobalCapacity : RequestCount / DenseSliceDivisor;
		Frame.SliceBudgets[Index] = {Slices[Index].SliceId, Capacity};
	}
	if (Workload == ESchedulerBenchmarkWorkload::InterruptBursts)
	{
		FSchedulerBenchmarkInputs::AddInterrupts(Frame);
	}
	if (Workload == ESchedulerBenchmarkWorkload::DegradationRecovery)
	{
		Frame.Pressure = FSchedulerBenchmarkInputs::SamplePressure(Tick);
	}
	return Frame;
}

void FSchedulerBenchmarkInputs::AddInterrupts(FSchedulerBenchmarkTick& Frame) noexcept
{
	constexpr FSchedulerTick BurstInterval = 8;
	constexpr FSchedulerWorkId InterruptStride = 3;
	if (Frame.Tick % BurstInterval != 0)
	{
		return;
	}
	for (FSchedulerRequest& Request : Frame.Requests)
	{
		if (Request.WorkId % InterruptStride == 0)
		{
			Request.DispatchKind = ESchedulerDispatchKind::ExplicitEvent;
			Request.WorkClass = ESchedulerWorkClass::Emergency;
		}
	}
}

std::optional<FSchedulerPressure> FSchedulerBenchmarkInputs::SamplePressure(const FSchedulerTick Tick) noexcept
{
	constexpr FSchedulerTick FirstBurstEnd = 12;
	constexpr FSchedulerTick RecoveryStarts = 18;
	constexpr FSchedulerTick RecoveryEnds = RecoveryStarts + 2 * FSchedulerDegradationConfig::DefaultRecoveryTicks;
	constexpr FSchedulerTick SecondBurst = 88;
	constexpr FSchedulerPressure Overload{980, 1'000};
	constexpr FSchedulerPressure Middle{900, 1'000};
	constexpr FSchedulerPressure Headroom{800, 1'000};
	if (Tick < FirstBurstEnd || Tick >= SecondBurst)
	{
		return Overload;
	}
	return Tick >= RecoveryStarts && Tick < RecoveryEnds ? Headroom : Middle;
}

bool FSchedulerBenchmarkInputs::KeepBacklog(const FSchedulerTick Tick,
	const std::span<const FSchedulerDecision> Decisions, std::vector<FSchedulerRequest>& Requests, bool& bHasAged)
{
	if (Decisions.size() != Requests.size())
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Decisions.size(); ++Index)
	{
		const FSchedulerDecision& Decision = Decisions[Index];
		if (Decision.WorkId != static_cast<FSchedulerWorkId>(Index) + 1)
		{
			return false;
		}
		FSchedulerRequest& Request = Requests[Index];
		bHasAged |= Request.FirstEligibleTick && Tick - *Request.FirstEligibleTick >= AgingWait;
		Request.FirstEligibleTick = Decision.FirstEligibleTick;
	}
	return true;
}

std::uint32_t FSchedulerBenchmarkInputs::Roll(std::mt19937& Random, const std::uint32_t Bound)
{
	return static_cast<std::uint32_t>(Random() % Bound);
}
}
