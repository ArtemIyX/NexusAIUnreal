#include "Scheduler/Scheduler.h"
#include "SchedulerOrdering.h"
#include "SchedulerTickPlan.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"

#include <algorithm>
#include <cstddef>

namespace Nexus::Scheduler
{
FSchedulerTickResult FScheduler::PlanTick(const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output)
{
	FSchedulerTickPlan Plan;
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
	FSchedulerOrdering::SortCandidates(Plan.Candidates, SortBackend(Plan.Candidates.size(), bUseSimdCandidateSort));
	for (const FSchedulerCandidate& Candidate : Plan.Candidates)
	{
		FScheduler::Admit(Input, Candidate, Plan);
	}

	Plan.Result.Status = ESchedulerStatus::Success;
	Plan.Result.DecisionCount = static_cast<FSchedulerCount>(Plan.Decisions.size());
	Plan.Result.SliceSummaryCount = static_cast<FSchedulerCount>(Plan.SliceSummaries.size());
	if (Plan.WorkOrder.empty())
	{
		std::ranges::copy(Plan.Decisions, Output.Decisions.begin());
	}
	else
	{
		for (std::size_t Index = 0; Index < Plan.WorkOrder.size(); ++Index)
		{
			Output.Decisions[Index] = Plan.Decisions[Plan.WorkOrder[Index].InputIndex];
		}
	}
	std::ranges::copy(Plan.SliceSummaries, Output.SliceSummaries.begin());
	State = NextState;
	return Plan.Result;
}

void FScheduler::Admit(
	const FSchedulerTickInput& Input, const FSchedulerCandidate& Candidate, FSchedulerTickPlan& Plan) noexcept
{
	const FSchedulerRequest& Request = Input.Requests[Candidate.InputIndex];
	FSchedulerTickResult& Result = Plan.Result;
	FSchedulerDecision& Decision = Plan.Decisions[Candidate.InputIndex];
	FSchedulerSliceSummary& Summary = Plan.SliceSummaries[Plan.RequestSlices[Candidate.InputIndex]];
	if (Request.GlobalCost > Plan.GlobalCapacity - Result.AdmittedGlobalCost
		|| Request.SliceCost > Summary.Capacity - Summary.AdmittedCost)
	{
		if (Candidate.Group == FSchedulerCandidate::ProtectedGroup)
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
