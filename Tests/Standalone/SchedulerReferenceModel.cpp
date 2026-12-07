#include "SchedulerReferenceModel.h"
#include "SchedulerReferencePlan.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <optional>

namespace Nexus::Scheduler::Tests
{
FSchedulerReferenceModel::FSchedulerReferenceModel(const FSchedulerConfig& InConfig)
	: Config(InConfig)
{
}

FSchedulerReferencePlan FSchedulerReferenceModel::Evaluate(const FSchedulerTickInput& Input)
{
	FSchedulerReferencePlan Plan;
	Plan.Result.Status = ESchedulerStatus::Success;
	Plan.Result.AppliedLevel = State.ActiveLevel;
	for (const FSchedulerSliceBudget& Slice : Input.Budget.SliceBudgets)
	{
		Plan.Summaries[Slice.SliceId] = {Slice.SliceId, Slice.Capacity, 0};
	}

	FPending Pending;
	Pending.reserve(Input.Requests.size());
	for (const FSchedulerRequest& Request : Input.Requests)
	{
		const FSchedulerDecision Decision = Classify(Request, Input.Tick);
		Plan.Decisions[Request.WorkId] = Decision;
		if (Decision.Disposition == ESchedulerDisposition::BudgetDeferred)
		{
			Pending.push_back(&Request);
		}
	}

	while (!Pending.empty())
	{
		const std::size_t Best = PickNext(Pending, Input.Tick);
		TryDispatch(*Pending[Best], Input.Budget.GlobalCapacity, Plan);
		Pending[Best] = Pending.back();
		Pending.pop_back();
	}

	UpdateLevel(Input);
	Plan.State = State;
	Plan.Result.NextLevel = State.ActiveLevel;
	Plan.Result.DecisionCount = static_cast<FSchedulerCount>(Plan.Decisions.size());
	Plan.Result.SliceSummaryCount = static_cast<FSchedulerCount>(Plan.Summaries.size());
	return Plan;
}

FSchedulerDecision FSchedulerReferenceModel::Classify(const FSchedulerRequest& Request, const FSchedulerTick Tick) const
{
	const FSchedulerSliceDefinition& Slice = Lookup(Request.SliceId);
	const FSchedulerOptionalPolicy& Policy = Slice.OptionalPolicies.at(State.ActiveLevel);
	const bool bIsProtected = IsProtected(Request);
	const FSchedulerTick Period = bIsProtected ? Slice.BasePeriodTicks : Policy.PeriodTicks;
	constexpr FSchedulerTick SliceSalt = 0x9E3779B97F4A7C15ULL;
	const FSchedulerTick Phase = (Request.OwnerId ^ (SliceSalt * Request.SliceId)) % Period;

	const bool bIsDue = Request.FirstEligibleTick.has_value()
					 || Request.DispatchKind == ESchedulerDispatchKind::ExplicitEvent || Phase == Tick % Period;
	if (!bIsDue)
	{
		return {Request.WorkId, ESchedulerDisposition::WaitingForCadence};
	}
	return {Request.WorkId,
		bIsProtected || Policy.bIsEnabled ? ESchedulerDisposition::BudgetDeferred
										  : ESchedulerDisposition::PolicyDeferred,
		Request.FirstEligibleTick.value_or(Tick)};
}

FSchedulerReferenceModel::FRank FSchedulerReferenceModel::Rank(
	const FSchedulerRequest& Request, const FSchedulerTick Tick) const
{
	constexpr unsigned ProtectedGroup = 0;
	constexpr unsigned AgedGroup = 1;
	constexpr unsigned RegularGroup = 2;
	const bool bIsProtected = IsProtected(Request);
	const FSchedulerTick OldestAgedTick = Tick >= Config.AgingWaitTicks ? Tick - Config.AgingWaitTicks : 0;
	const bool bIsAged = !bIsProtected && Tick >= Config.AgingWaitTicks && Request.FirstEligibleTick
					  && *Request.FirstEligibleTick <= OldestAgedTick;
	const unsigned Group = bIsProtected ? ProtectedGroup : (bIsAged ? AgedGroup : RegularGroup);
	return {Group, bIsAged ? *Request.FirstEligibleTick : 0, static_cast<unsigned>(Request.WorkClass),
		-static_cast<std::int64_t>(Request.BasePriority), Request.WorkId};
}

std::size_t FSchedulerReferenceModel::PickNext(const FPending& Pending, const FSchedulerTick Tick) const
{
	assert(!Pending.empty());
	std::size_t Best = 0;
	FRank BestRank = Rank(*Pending.front(), Tick);
	for (std::size_t Index = 1; Index < Pending.size(); ++Index)
	{
		const FRank Candidate = Rank(*Pending[Index], Tick);
		if (Candidate < BestRank)
		{
			Best = Index;
			BestRank = Candidate;
		}
	}
	return Best;
}

void FSchedulerReferenceModel::TryDispatch(
	const FSchedulerRequest& Request, const FSchedulerBudgetUnits Capacity, FSchedulerReferencePlan& Plan) const
{
	FSchedulerDecision& Decision = Plan.Decisions.at(Request.WorkId);
	FSchedulerSliceSummary& Summary = Plan.Summaries.at(Request.SliceId);
	const std::uint64_t GlobalCost = static_cast<std::uint64_t>(Plan.Result.AdmittedGlobalCost) + Request.GlobalCost;
	const std::uint64_t SliceCost = static_cast<std::uint64_t>(Summary.AdmittedCost) + Request.SliceCost;
	if (GlobalCost <= Capacity && SliceCost <= Summary.Capacity)
	{
		Plan.Result.AdmittedGlobalCost = static_cast<FSchedulerBudgetUnits>(GlobalCost);
		Summary.AdmittedCost = static_cast<FSchedulerBudgetUnits>(SliceCost);
		Decision = {Request.WorkId, ESchedulerDisposition::Run, std::nullopt, Plan.Result.RunCount};
		++Plan.Result.RunCount;
	}
	else if (IsProtected(Request))
	{
		Decision.Disposition = ESchedulerDisposition::ProtectedBudgetShortfall;
		Plan.Result.bHasProtectedShortfall = true;
	}
}

const FSchedulerSliceDefinition& FSchedulerReferenceModel::Lookup(const FSchedulerSliceId SliceId) const
{
	for (const FSchedulerSliceDefinition& Slice : Config.Slices)
	{
		if (Slice.SliceId == SliceId)
		{
			return Slice;
		}
	}
	assert(false && "Reference fixture supplied an unknown slice");
	return Config.Slices.front();
}

bool FSchedulerReferenceModel::IsProtected(const FSchedulerRequest& Request) const
{
	return Request.WorkClass == ESchedulerWorkClass::Emergency || Lookup(Request.SliceId).bIsProtected;
}

void FSchedulerReferenceModel::UpdateLevel(const FSchedulerTickInput& Input)
{
	if (!State.LastSuccessfulTick || Input.Tick - *State.LastSuccessfulTick != 1)
	{
		State.HeadroomStreak = 0;
	}
	State.LastSuccessfulTick = Input.Tick;
	if (!Input.Pressure)
	{
		State.HeadroomStreak = 0;
		return;
	}

	const FSchedulerPressure& Sample = *Input.Pressure;
	const std::uint64_t Scaled = 1'000ULL * Sample.ProjectedDemand;
	const std::uint64_t IntegralRatio = Scaled / Sample.Capacity;
	const std::uint64_t Remainder = Scaled % Sample.Capacity;
	if (IntegralRatio >= Config.Degradation.EnterPermille)
	{
		const unsigned Maximum = Config.Degradation.LevelCount - 1U;
		State.ActiveLevel = static_cast<FSchedulerLevel>(std::min(State.ActiveLevel + 1U, Maximum));
		State.HeadroomStreak = 0;
		return;
	}
	if (IntegralRatio > Config.Degradation.ExitPermille
		|| (IntegralRatio == Config.Degradation.ExitPermille && Remainder != 0))
	{
		State.HeadroomStreak = 0;
		return;
	}
	++State.HeadroomStreak;
	if (State.HeadroomStreak == Config.Degradation.RecoveryTicks)
	{
		State.ActiveLevel = static_cast<FSchedulerLevel>(State.ActiveLevel > 0 ? State.ActiveLevel - 1U : 0U);
		State.HeadroomStreak = 0;
	}
}
}
