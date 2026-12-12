#include "SpatialFakeNav.h"
#include "SpatialFakePhysics.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <cstdio>
#include <limits>

namespace Nexus::Spatial::Tests
{
class FSpatialProviderTest
{
public:
	[[nodiscard]] static bool Run() noexcept;

private:
	[[nodiscard]] static bool CheckSnapshot(FSpatialFakeNav& Nav) noexcept;
	[[nodiscard]] static bool CheckQueries(FSpatialFakeNav& Nav) noexcept;
	[[nodiscard]] static bool CheckReachabilityRejections(FSpatialFakeNav& Nav,
		const FSpatialNavLocation& Origin, const std::array<FSpatialNavLocation, 2>& Destinations) noexcept;
	[[nodiscard]] static bool CheckDrain() noexcept;

	static constexpr FSpatialRevision Initial{{1, 9}, 1, 1, 1};
	static constexpr FSpatialRevision Updated{{1, 9}, 2, 2, 2};
	static constexpr FSpatialRevision Rebuilt{{1, 9}, 3, 3, 3};
};

bool FSpatialProviderTest::CheckSnapshot(FSpatialFakeNav& Nav) noexcept
{
	FSpatialNavLease Snapshot;
	if (Nav.AcquireTile(Initial, Snapshot) != ESpatialStatus::Unavailable || Nav.Publish(Initial) != ESpatialStatus::Ready
		|| Nav.AcquireTile(Initial, Snapshot) != ESpatialStatus::Ready || !Snapshot)
	{
		return false;
	}
	const std::span<const FSpatialBoundary> Edges = Snapshot->GetBoundaries();
	if (Edges.size() != 2 || Edges[0].Id != 1 || Edges[0].Kind != ESpatialBoundaryKind::Obstacle
		|| Edges[1].Id != 2 || Edges[1].Kind != ESpatialBoundaryKind::DropOff)
	{
		return false;
	}
	const FSpatialNavSnapshot* Previous = Snapshot.get();
	for (std::size_t Allocation = 0; Allocation < 2; ++Allocation)
	{
		const RuntimeSupport::FAllocationFailureScope Failure(Allocation);
		if (FSpatialNavSnapshot::Create(Updated, Edges, Snapshot) != ESpatialStatus::AllocationFailure || Snapshot.get() != Previous)
		{
			return false;
		}
	}
	const FSpatialBoundary Duplicate[]{Edges[0], Edges[0]};
	const FSpatialBoundary Vertical[]{ {3, 1, {0, 0, 0}, {0, 0, 1}, ESpatialBoundaryKind::Obstacle} };
	if (FSpatialNavSnapshot::Create(Updated, Duplicate, Snapshot) != ESpatialStatus::InvalidInput
		|| Snapshot.get() != Previous
		|| FSpatialNavSnapshot::Create(Updated, Vertical, Snapshot) != ESpatialStatus::InvalidInput
		|| Snapshot.get() != Previous || Nav.Publish(Updated) != ESpatialStatus::Ready)
	{
		return false;
	}
	return Nav.AcquireTile(Initial, Snapshot) == ESpatialStatus::StaleRevision
		&& Snapshot.get() == Previous && Snapshot->GetRevision() == Initial && Snapshot->GetBoundaries().size() == 2;
}

bool FSpatialProviderTest::CheckQueries(FSpatialFakeNav& Nav) noexcept
{
	FSpatialNavLocation Origin;
	std::array<FSpatialNavLocation, 2> Destinations;
	if (Nav.Project(Initial, {{-3, 0, 1}, 2}, Origin) != ESpatialStatus::Ready
		|| Nav.Project(Initial, {{-2, 1, 0}, 1}, Destinations[0]) != ESpatialStatus::Ready
		|| Nav.Project(Initial, {{4, 0, 0}, 1}, Destinations[1]) != ESpatialStatus::Ready
		|| Nav.Project(Initial, {{-2, -5, 0}, 1}, Origin) != ESpatialStatus::Empty || Origin.Polygon != 1)
	{
		return false;
	}
	std::array<FSpatialPathResult, 2> Paths;
	if (Nav.TestReachability(Initial, {Origin, Destinations, 10}, Paths) != ESpatialStatus::Ready
		|| !Paths[0].bIsReachable || Paths[1].bIsReachable || !CheckReachabilityRejections(Nav, Origin, Destinations))
	{
		return false;
	}

	FSpatialFakePhysics Physics;
	Physics.Publish(Initial);
	FSpatialRay Rays[]
	{
		{{-1, 0, 1}, {1, 0, 1}},
		{{-1, 3, 1}, {1, 3, 1}},
	};
	FSpatialTicket Ticket;
	if (Physics.SubmitRays({Initial, Rays}, Ticket) != ESpatialStatus::Pending || !Ticket.IsValid())
	{
		return false;
	}
	Rays[0] = Rays[1];
	Physics.Finish();
	std::array<FSpatialRayHit, 2> Results;
	if (Physics.PollRays(Ticket, std::span{Results}.first(1)).Status != ESpatialStatus::Capacity || !Physics.GetRetainedRevision().IsValid())
	{
		return false;
	}
	const FSpatialPoll Poll = Physics.PollRays(Ticket, Results);
	return Poll.Status == ESpatialStatus::Ready && Poll.Count == Results.size()
		&& Results[0].bIsBlocking && Results[0].Obstacle == 7 && Results[0].Material == 3 && Results[0].Distance == 1.0
		&& !Results[1].bIsBlocking && !Physics.GetRetainedRevision().IsValid();
}

bool FSpatialProviderTest::CheckReachabilityRejections(FSpatialFakeNav& Nav, const FSpatialNavLocation& Origin,
	const std::array<FSpatialNavLocation, 2>& Destinations) noexcept
{
	std::array Paths{FSpatialPathResult{123.0, true}, FSpatialPathResult{456.0, true}};
	constexpr double Cost = 10.0;
	constexpr std::size_t OriginOnly = 1;
	if (Nav.TestReachability(Initial, {Origin, Destinations, Cost}, std::span{Paths}.first(1)) != ESpatialStatus::Capacity
		|| Nav.TestReachability(Initial, {Origin, Destinations, Cost, OriginOnly}, Paths) != ESpatialStatus::SearchBudgetExhausted)
	{
		return false;
	}
	std::array<FSpatialNavLocation, 2> Invalid = Destinations;
	Invalid.back().Position.Z = std::numeric_limits<double>::quiet_NaN();
	if (Nav.TestReachability(Initial, {Origin, Invalid, Cost}, Paths) != ESpatialStatus::InvalidInput)
	{
		return false;
	}
	Invalid = Destinations;
	Invalid.back().Polygon = 0;
	return Nav.TestReachability(Initial, {Origin, Invalid, Cost}, Paths) == ESpatialStatus::InvalidInput
		&& Nav.TestReachability(Initial, {Origin, Destinations, -1.0}, Paths) == ESpatialStatus::InvalidInput
		&& Nav.TestReachability(Initial, {Origin, Destinations, std::numeric_limits<double>::infinity()}, Paths) == ESpatialStatus::InvalidInput
		&& Paths.front().bIsReachable && Paths.front().Cost == 123.0 && Paths.back().bIsReachable && Paths.back().Cost == 456.0;
}

bool FSpatialProviderTest::CheckDrain() noexcept
{
	FSpatialFakePhysics Physics;
	Physics.Publish(Initial);
	const FSpatialRay Rays[]{{{-1, 0, 1}, {1, 0, 1}}};
	FSpatialTicket Old;
	if (Physics.SubmitRays({Initial, Rays}, Old) != ESpatialStatus::Pending)
	{
		return false;
	}
	Physics.Publish(Updated);
	const FSpatialRevision& Retained = Physics.GetRetainedRevision();
	if (Retained != Initial)
	{
		return false;
	}
	Physics.RequestCancel(Old);
	Physics.RequestCancel(Old);
	FSpatialRayHit Sentinel;
	Sentinel.Obstacle = 99;
	FSpatialTicket Next = Old;
	if (Physics.PollRays(Old, {&Sentinel, 1}).Status != ESpatialStatus::Pending
		|| Physics.SubmitRays({Updated, Rays}, Next) != ESpatialStatus::Capacity || Next != Old)
	{
		return false;
	}
	Physics.Finish();
	if (Physics.PollRays(Old, {&Sentinel, 1}).Status != ESpatialStatus::Cancelled || Retained.IsValid() || Sentinel.Obstacle != 99
		|| Physics.SubmitRays({Updated, Rays}, Next) != ESpatialStatus::Pending || Next == Old)
	{
		return false;
	}
	if (Physics.PollRays(Old, {&Sentinel, 1}).Status != ESpatialStatus::InvalidInput)
	{
		return false;
	}
	Physics.Publish(Rebuilt);
	Physics.Finish();
	return Physics.PollRays(Next, {&Sentinel, 1}).Status == ESpatialStatus::StaleRevision
		&& !Retained.IsValid() && Sentinel.Obstacle == 99;
}

bool FSpatialProviderTest::Run() noexcept
{
	FSpatialFakeNav SnapshotNav;
	FSpatialFakeNav QueryNav;
	return CheckSnapshot(SnapshotNav) && QueryNav.Publish(Initial) == ESpatialStatus::Ready
		&& CheckQueries(QueryNav) && CheckDrain();
}
}

int main()
{
	if (Nexus::Spatial::Tests::FSpatialProviderTest::Run())
	{
		return 0;
	}
	std::fputs("Spatial provider contract failed\n", stderr);
	return 1;
}
