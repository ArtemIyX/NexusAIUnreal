#pragma once

#include "SpatialFakeNav.h"

namespace Nexus::Spatial::Tests
{
class FSpatialQueryServiceTestNav final : public INavQuery
{
public:
	explicit FSpatialQueryServiceTestNav(FSpatialFakeNav& InPort) noexcept : Port(InPort) {}

	ESpatialStatus AcquireTile(const FSpatialRevision& Revision, FSpatialNavLease& Out) noexcept override
	{
		if (Alternate && Revision == Alternate->GetRevision())
		{
			Out = Alternate;
			return ESpatialStatus::Ready;
		}
		return Port.AcquireTile(Revision, Out);
	}

	ESpatialStatus Project(const FSpatialRevision& Revision, const FSpatialProjection& Request,
		FSpatialNavLocation& Out) noexcept override
	{
		return Port.Project(ResolveRevision(Revision), Request, Out);
	}

	ESpatialStatus TestReachability(const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Request,
		std::span<FSpatialPathResult> Results) noexcept override
	{
		++Calls;
		LastDestinations = Request.Destinations.size();
		for (const FSpatialNavLocation& Goal : Request.Destinations)
		{
			if (BadGoal.Polygon != 0 && Goal.Polygon == BadGoal.Polygon && Goal.Position == BadGoal.Position)
			{
				return GoalFailure;
			}
		}
		return LastDestinations > MaxGoals ? ESpatialStatus::SearchBudgetExhausted
			: Port.TestReachability(ResolveRevision(Revision), Request, Results);
	}

	FSpatialFakeNav& Port;
	std::size_t Calls = 0;
	std::size_t LastDestinations = 0;
	std::size_t MaxGoals = FSpatialLimits::MaxDestinations;
	FSpatialNavLocation BadGoal;
	ESpatialStatus GoalFailure = ESpatialStatus::StaleRevision;
	FSpatialNavLease Alternate;
	FSpatialRevision Canonical;

private:
	[[nodiscard]] FSpatialRevision ResolveRevision(const FSpatialRevision& Revision) const noexcept
	{
		return Alternate && Revision == Alternate->GetRevision() ? Canonical : Revision;
	}
};
}
