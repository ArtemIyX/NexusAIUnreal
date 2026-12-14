#include "SpatialQueryServiceState.h"
#include "SpatialTrace.h"
#include "SpatialQueryServiceNavBatch.h"
#include "SpatialQueryJobData.h"

namespace Nexus::Spatial
{
class FSpatialQueryServiceNavFailure
{
public:
	[[nodiscard]] static bool MayDependOnDestination(ESpatialStatus Status) noexcept
	{
		return Status == ESpatialStatus::SearchBudgetExhausted || Status == ESpatialStatus::StaleRevision
			|| Status == ESpatialStatus::Capacity || Status == ESpatialStatus::InvalidInput || Status == ESpatialStatus::Failed;
	}
};

void FSpatialQueryServiceState::SearchNavigation(std::size_t Count) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_QuerySharedNavigation);
	std::array<bool, FSpatialQueryServiceLimits::MaxSlots> Deferred{};
	const std::span<const std::size_t> Ordered = OrderedSlots();
	for (std::size_t BaseOrder = 0; BaseOrder < Ordered.size() && Stats.NavigationSearches < Count; ++BaseOrder)
	{
		const std::size_t BaseIndex = Ordered[BaseOrder];
		FSpatialQueryServiceSlot& Base = Slots[BaseIndex];
		if (Deferred[BaseIndex] || Base.Job.GetStage() != ESpatialQueryStage::Navigation)
		{
			continue;
		}
		const FSpatialReachabilityRequest Query = Base.Job.Data->BuildNavigationRequest();
		FSpatialQueryServiceNavBatch Batch(Base.Revision, Query);
		if (!Batch.Add(BaseIndex, Query.Destinations))
		{
			Base.Status = Base.Job.Data->Finish(ESpatialStatus::Capacity, Base.Result);
			continue;
		}
		for (std::size_t CandidateIndex : Ordered.subspan(BaseOrder + 1))
		{
			FSpatialQueryServiceSlot& Member = Slots[CandidateIndex];
			if (Base.bNeedsOwnNavigation || Deferred[CandidateIndex] || Member.bNeedsOwnNavigation
				|| Member.Job.GetStage() != ESpatialQueryStage::Navigation)
			{
				continue;
			}
			const FSpatialReachabilityRequest Candidate = Member.Job.Data->BuildNavigationRequest();
			if (Batch.Matches(Member.Revision, Candidate))
			{
				Deferred[CandidateIndex] = !Batch.Add(CandidateIndex, Candidate.Destinations);
			}
		}
		const ESpatialStatus Status = RunNavigationBatch(Base.Revision, Batch);
		if (FSpatialQueryServiceNavFailure::MayDependOnDestination(Status) && Batch.GetMembers().size() > 1)
		{
			for (const FSpatialQueryServiceNavMember& Member : Batch.GetMembers())
			{
				FSpatialQueryServiceSlot& Slot = Slots[Member.Slot];
				++Slot.Job.Data->Stats.NavSearches;
				Slot.bNeedsOwnNavigation = true;
				Deferred[Member.Slot] = true;
			}
		}
	}
	for (std::size_t Index : Ordered)
	{
		if (Slots[Index].Job.GetStage() == ESpatialQueryStage::Navigation)
		{
			++Stats.NavigationDeferred;
		}
	}
}

ESpatialStatus FSpatialQueryServiceState::RunNavigationBatch(const FSpatialRevision& Revision,
	const FSpatialQueryServiceNavBatch& Batch) noexcept
{
	const FSpatialReachabilityRequest Query = Batch.GetQuery();
	std::array<FSpatialPathResult, FSpatialLimits::MaxDestinations> UnionResults;
	const std::span<FSpatialPathResult> Results = std::span{UnionResults}.first(Query.Destinations.size());
	++Stats.NavigationSearches;
	Stats.NavigationDestinations += Results.size();
	Stats.NavigationMembers += Batch.GetMembers().size();
	const ESpatialStatus Status = Nav.TestReachability(Revision, Query, Results);
	if (FSpatialQueryServiceNavFailure::MayDependOnDestination(Status) && Batch.GetMembers().size() > 1)
	{
		return Status;
	}
	std::array<FSpatialPathResult, FSpatialQueryLimits::MaxCandidates> OrderedResults;
	for (const FSpatialQueryServiceNavMember& Member : Batch.GetMembers())
	{
		FSpatialQueryServiceSlot& Slot = Slots[Member.Slot];
		const std::span<FSpatialPathResult> MemberResults = std::span{OrderedResults}.first(Member.Count);
		if (Status == ESpatialStatus::Ready)
		{
			for (std::size_t Index = 0; Index < Member.Count; ++Index)
			{
				MemberResults[Index] = Results[Member.Mapping[Index]];
			}
		}
		Slot.Status = Slot.Job.Data->AcceptNavigation(Status, MemberResults);
		if (Slot.Status != ESpatialStatus::Pending)
		{
			Slot.Status = Slot.Job.Data->Finish(Slot.Status, Slot.Result);
		}
	}
	return Status;
}
}
