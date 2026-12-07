#include "Scheduler/Scheduler.h"
#include "SchedulerTickPlan.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"

#include <algorithm>
#include <cassert>
#include <cstddef>

namespace Nexus::Scheduler
{
FSchedulerTickResult FScheduler::PlanTick(const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output)
{
	const ESchedulerStatus Status = ValidateTick(Input, Output);
	if (Status != ESchedulerStatus::Success)
	{
		return {Status};
	}

	FSchedulerTickPlan Plan;
	PrepareSliceSummaries(Input, Plan);
	PrepareCandidates(Input, Plan);
	std::sort(Plan.Candidates.begin(), Plan.Candidates.end(), FScheduler::SortByAdmissionOrder);
	for (const FSchedulerCandidate& Candidate : Plan.Candidates)
	{
		FScheduler::Admit(Candidate, Plan, Input.Budget.GlobalCapacity);
	}

	std::sort(Plan.Decisions.begin(), Plan.Decisions.end(), FScheduler::SortByWorkId);
	Plan.Result.Status = ESchedulerStatus::Success;
	Plan.Result.DecisionCount = static_cast<FSchedulerCount>(Plan.Decisions.size());
	Plan.Result.SliceSummaryCount = static_cast<FSchedulerCount>(Plan.SliceSummaries.size());
	std::copy(Plan.Decisions.begin(), Plan.Decisions.end(), Output.Decisions.begin());
	std::copy(Plan.SliceSummaries.begin(), Plan.SliceSummaries.end(), Output.SliceSummaries.begin());
	State.LastSuccessfulTick = Input.Tick;
	return Plan.Result;
}

void FScheduler::PrepareSliceSummaries(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const
{
	Plan.SliceSummaries.reserve(Slices.size());
	for (const FSchedulerSliceDefinition& Slice : Slices)
	{
		Plan.SliceSummaries.push_back({Slice.SliceId, 0, 0});
	}
	for (const FSchedulerSliceBudget& Budget : Input.Budget.SliceBudgets)
	{
		const std::size_t SliceIndex = FindSliceIndex(Budget.SliceId);
		assert(SliceIndex < Plan.SliceSummaries.size());
		Plan.SliceSummaries[SliceIndex].Capacity = Budget.Capacity;
	}
}

void FScheduler::PrepareCandidates(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const
{
	Plan.Decisions.reserve(Input.Requests.size());
	Plan.Candidates.reserve(Input.Requests.size());
	for (const FSchedulerRequest& Request : Input.Requests)
	{
		const std::size_t SliceIndex = FindSliceIndex(Request.SliceId);
		assert(SliceIndex < Slices.size());
		FSchedulerDecision& Decision = Plan.Decisions.emplace_back();
		Decision.WorkId = Request.WorkId;
		if (!FScheduler::IsDue(Request, Input.Tick, Slices[SliceIndex].BasePeriodTicks))
		{
			continue;
		}
		Decision.Disposition = ESchedulerDisposition::BudgetDeferred;
		Decision.FirstEligibleTick = Request.FirstEligibleTick.value_or(Input.Tick);
		Plan.Candidates.push_back({&Request, Plan.Decisions.size() - 1, SliceIndex});
	}
}

void FScheduler::Admit(
	const FSchedulerCandidate& Candidate, FSchedulerTickPlan& Plan, const FSchedulerBudgetUnits GlobalCapacity) noexcept
{
	assert(Candidate.Request != nullptr);
	const FSchedulerRequest& Request = *Candidate.Request;
	FSchedulerTickResult& Result = Plan.Result;
	FSchedulerSliceSummary& Summary = Plan.SliceSummaries[Candidate.SliceIndex];
	if (Request.GlobalCost > GlobalCapacity - Result.AdmittedGlobalCost
		|| Request.SliceCost > Summary.Capacity - Summary.AdmittedCost)
	{
		return;
	}

	Result.AdmittedGlobalCost += Request.GlobalCost;
	Summary.AdmittedCost += Request.SliceCost;
	FSchedulerDecision& Decision = Plan.Decisions[Candidate.DecisionIndex];
	Decision.Disposition = ESchedulerDisposition::Run;
	Decision.FirstEligibleTick.reset();
	Decision.RunOrdinal = Result.RunCount;
	++Result.RunCount;
}
}
