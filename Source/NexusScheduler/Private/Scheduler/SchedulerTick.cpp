#include "Scheduler/Scheduler.h"
#include "SchedulerOrdering.h"
#include "SchedulerTickPlan.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <span>

namespace Nexus::Scheduler
{
FSchedulerTickResult FScheduler::PlanTick(const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output)
{
	if (!bIsInitialized)
	{
		return {ESchedulerStatus::Uninitialized};
	}
	if (!TickScratch)
	{
		TickScratch = std::make_unique<FSchedulerTickPlan>();
	}
	FSchedulerTickPlan& Plan = *TickScratch;
	Plan.Reset();
	const ESchedulerStatus Status = ValidateTick(Input, Output, Plan);
	if (Status != ESchedulerStatus::Success)
	{
		return {Status};
	}

	const FSchedulerState NextState = EvaluateNextState(Input);
	Plan.Tick = Input.Tick;
	Plan.GlobalCapacity = Input.Budget.GlobalCapacity;
	Plan.Result.AppliedLevel = State.ActiveLevel;
	Plan.Result.NextLevel = NextState.ActiveLevel;
	PrepareSliceFacts(Plan);
	PrepareCandidates(Input, Plan);
	AdmitPreparedCandidates(Input, Plan);

	Plan.Result.Status = ESchedulerStatus::Success;
	Plan.Result.DecisionCount = static_cast<FSchedulerCount>(Plan.Decisions.size());
	Plan.Result.SliceSummaryCount = static_cast<FSchedulerCount>(Plan.SliceSummaries.size());
	FScheduler::PublishDecisions(Plan, Output);
	std::ranges::copy(Plan.SliceSummaries, Output.SliceSummaries.begin());
	State = NextState;
	return Plan.Result;
}

void FScheduler::PublishDecisions(const FSchedulerTickPlan& Plan, const FSchedulerTickOutput& Output)
{
	if (Plan.bAreDecisionsCanonical || (Plan.DenseWorkOrder.empty() && Plan.WorkOrder.empty()))
	{
		std::ranges::copy(Plan.Decisions, Output.Decisions.begin());
		return;
	}
	if (!Plan.DenseWorkOrder.empty())
	{
		for (std::size_t Index = 0; Index < Plan.DenseWorkOrder.size(); ++Index)
		{
			Output.Decisions[Index] = Plan.Decisions[Plan.DenseWorkOrder[Index] - 1];
		}
		return;
	}
	for (std::size_t Index = 0; Index < Plan.WorkOrder.size(); ++Index)
	{
		Output.Decisions[Index] = Plan.Decisions[Plan.WorkOrder[Index].InputIndex];
	}
}

void FScheduler::AdmitPreparedCandidates(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const
{
	if (bIsAutomaticSort && Plan.Candidates.size() >= FSchedulerOrdering::CanonicalSortMinimum)
	{
		FScheduler::AdmitCanonicalGroups(Input, Plan);
		return;
	}

	FSchedulerOrdering::SortCandidates(
		Plan.Candidates, Plan.RankScratch, SortBackend(Plan.Candidates.size(), bUseSimdCandidateSort));
	for (const FSchedulerCandidate& Candidate : Plan.Candidates)
	{
		FScheduler::Admit(Input, Candidate, Plan);
	}
}

void FScheduler::AdmitCanonicalGroups(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan)
{
	const FSchedulerOrdering::FGroupSizes Sizes =
		FSchedulerOrdering::SeparateCanonicalGroups(Plan.Candidates, Plan.RankScratch);
	std::size_t Offset = 0;
	for (std::size_t Index = 0; Index < Sizes.size() && Plan.Result.AdmittedGlobalCost < Plan.GlobalCapacity; ++Index)
	{
		const std::size_t Count = Sizes[Index];
		if (Count == 0)
		{
			continue;
		}
		const std::span<FSchedulerCandidate> Group = std::span{Plan.Candidates}.subspan(Offset, Count);
		FSchedulerOrdering::RankGroup(Group, Plan.RankScratch, Index == FSchedulerCandidate::AgedGroup);
		FScheduler::AdmitCanonicalGroup(Input, Group, Plan);
		Offset += Count;
	}
}

void FScheduler::AdmitCanonicalGroup(const FSchedulerTickInput& Input, const std::span<const FSchedulerCandidate> Group,
	FSchedulerTickPlan& Plan) noexcept
{
	std::size_t Index = 0;
	for (; Index < Group.size() && Plan.Result.AdmittedGlobalCost < Plan.GlobalCapacity; ++Index)
	{
		FScheduler::Admit(Input, Group[Index], Plan);
	}
	if (Index == Group.size() || Group[Index].ReadGroup() != FSchedulerCandidate::ProtectedGroup)
	{
		return;
	}

	// Positive costs rule out every remaining request. Optional decisions already carry their deferral.
	Plan.Result.bHasProtectedShortfall = true;
	for (const FSchedulerCandidate& Candidate : Group.subspan(Index))
	{
		Plan.Decisions[Candidate.DecisionIndex].Disposition = ESchedulerDisposition::ProtectedBudgetShortfall;
	}
}

void FScheduler::Admit(
	const FSchedulerTickInput& Input, const FSchedulerCandidate& Candidate, FSchedulerTickPlan& Plan) noexcept
{
	const FSchedulerRequest& Request = Input.Requests[Candidate.InputIndex];
	FSchedulerTickResult& Result = Plan.Result;
	FSchedulerDecision& Decision = Plan.Decisions[Candidate.DecisionIndex];
	FSchedulerSliceSummary& Summary = Plan.SliceSummaries[Plan.RequestSlices[Candidate.InputIndex]];
	if (Request.GlobalCost > Plan.GlobalCapacity - Result.AdmittedGlobalCost
		|| Request.SliceCost > Summary.Capacity - Summary.AdmittedCost)
	{
		if (Candidate.ReadGroup() == FSchedulerCandidate::ProtectedGroup)
		{
			Decision.Disposition = ESchedulerDisposition::ProtectedBudgetShortfall;
			Result.bHasProtectedShortfall = true;
		}
		return;
	}

	Result.AdmittedGlobalCost += Request.GlobalCost;
	Summary.AdmittedCost += Request.SliceCost;
	Decision.Disposition = ESchedulerDisposition::Run;
	Decision.FirstEligibleTick.reset();
	Decision.RunOrdinal = Result.RunCount;
	++Result.RunCount;
}
}
